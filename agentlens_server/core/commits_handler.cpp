#include "commits_handler.h"

#include "../analytics/drift.h"
#include "../analytics/introductions.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"

using nlohmann::json;

namespace
{
    // Copies into commits the histories of the latest earlier snapshot for the config files
    // no commit changed since. Returns true if it copied any.
    bool reuseEarlierHistories(const std::string& repoName, const RepoSnapshot& repoSnap,
                               CommitCollection& commits)
    {
        JsonSnapshotStore store;
        const auto earlier = store.loadLatestWithCommits(repoName, repoSnap.getSha());
        if (!earlier || !earlier->getCommits().has_value())
            return false;

        auto [response, changed] = changedBetween(repoName, earlier->getSha(), repoSnap.getSha());
        if (!response.ok() || !changed)
        {
            logLine("not reusing the histories of " + repoName + "@" + earlier->getSha() + ": " +
                    (response.ok() ? "not an ancestor, or too many changes" : response.error));
            return false;
        }

        const auto& earlierFiles = earlier->getCommits()->getFiles();
        int reused = 0;
        for (const auto& config : repoSnap.getConfigFiles().getConfigs())
        {
            const std::string path = config.getPath().string();
            auto file = earlierFiles.find(path);
            if (file == earlierFiles.end() || changed->count(path) > 0 ||
                file->second.status == FetchStatus::Interrupted)
                continue;   // fetched by updateCommits
            commits.setFileCommits(path, file->second);
            ++reused;
        }
        logLine("reused " + std::to_string(reused) + " histories of " + repoName + " from " + earlier->getSha());
        return reused > 0;
    }

    // Saves the commit histories into the snapshot of this commit. Failures are logged, not returned.
    void saveCommitsSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                             CommitCollection commits)
    {

        auto snap = newSnapshot(repoName, metadata, /*fetchComplete=*/false);
        if (!snap)
            return;
        snap->setCommits(std::move(commits));

        // TODO: Check that directory exists here
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveCommits(*snap))
            logLine("could not save commits snapshot of " + repoName + ": " + ec.message());
    }

    // {"complete": true, "files": {"<path>": {"complete": ..., "commits": [...]}, ...},
    //  "mirrors": [{"folder": ..., "status": ..., "files": [...]}, ...],
    //  "introductions": [{"type": ..., "path": ..., "sha": ..., "date": ..., "complete": ...}, ...]}
    json commitsReply(const CommitCollection &commits, const ConfigFileCollection &configs)
    {
        json reply;
        reply["complete"] = commits.isComplete();
        reply["files"] = commits;
        reply["mirrors"] = findDuplicateGroups(configs, commits);
        reply["introductions"] = findTypeIntroductions(configs, commits);
        return reply;
    }
} // namespace

std::tuple<GitHubResponse, std::optional<std::set<std::string>>> changedBetween(const std::string& repoName,
                                                                              const std::string& a,
                                                                              const std::string& b)
{
    auto [response, changed] = getChangedFiles(repoName, a, b);
    if (!response.ok() || changed)
        return {response, changed};
    return getChangedFiles(repoName, b, a);
}

std::optional<ApiResponse> updateCommits(const std::string& repoName, const GitHubMetadata& metadata,
                                         const RepoSnapshot& repoSnap, CommitCollection& commits)
{
    // Start from the cached commits, or else from an earlier snapshot's.
    bool reused = false;
    if (repoSnap.getCommits().has_value())
        commits = repoSnap.getCommits().value();
    else
        reused = reuseEarlierHistories(repoName, repoSnap, commits);

    bool fetchedAny = false;
    for (const auto& file : repoSnap.getConfigFiles().getConfigs())
    {
        std::string path = file.getPath().string();
        if (!commits.needsFetching(path))
            continue;

        auto [response, fileCommits] = getGitHubCommits(repoName, metadata.commitSha, path);
        if (response.ok())
        {
            // set commits for this file, then continue
            commits.setFileCommits(path, std::move(fileCommits));
            fetchedAny = true;
            continue;
        }

        // Nothing to show at all: report the error.
        if (commits.getFiles().empty())
        {
            return errorResponse(response.responseStatus, "Could not get commits for repository " +
                                 repoName + ": " + response.error);
        }

        // Otherwise stop and keep what we have. Files without history yet are added
        // as interrupted with no commits.
        logLine("stopped fetching commits of " + repoName + " at " + path + ": " + response.error);
        for (const auto& config : repoSnap.getConfigFiles().getConfigs())
        {
            const std::string missing = config.getPath().string();
            if (commits.getFiles().count(missing) == 0)
                commits.setFileCommits(missing, FileCommits{});   // status starts as Interrupted
        }
        break;
    }

    // Saved only if something was fetched or reused. Saving moves the commits, so it gets a copy.
    if (fetchedAny || reused)
        saveCommitsSnapshot(repoName, metadata, commits);
    return std::nullopt;
}

bool hasInterrupted(const CommitCollection& commits)
{
    for (const auto& [path, file] : commits.getFiles())
    {
        if (file.status == FetchStatus::Interrupted)
            return true;
    }
    return false;
}

std::optional<std::vector<FileChange>> loadCachedCommitFiles(const std::string& repoName, const std::string& sha,
                                                             JsonSnapshotStore& store)
{
    auto cached = store.loadCommitFiles(repoName, sha);
    if (!cached || !cached->contains("files") || !(*cached)["files"].is_array())
        return std::nullopt;
    std::vector<FileChange> files;
    for (const json& entry : (*cached)["files"])
    {
        if (entry.is_object())
            files.push_back(FileChange{entry.value("filename", ""), entry.value("status", ""),
                                       entry.value("previous_filename", "")});
    }
    return files;
}

std::tuple<GitHubResponse, std::vector<FileChange>> getCommitFilesCached(const std::string& repoName,
                                                                        const std::string& sha,
                                                                        JsonSnapshotStore& store,
                                                                        int& requests)
{
    if (auto cached = loadCachedCommitFiles(repoName, sha, store))
        return {GitHubResponse{}, *cached};

    ++requests;
    auto [response, fetched] = getCommitFiles(repoName, sha);
    if (!response.ok())
        return {response, fetched};

    json toSave = {{"files", json::array()}};
    for (const FileChange& change : fetched)
    {
        toSave["files"].push_back({{"filename", change.filename}, {"status", change.status},
                                   {"previous_filename", change.previousFilename}});
    }
    if (const std::error_code ec = store.saveCommitFiles(repoName, sha, toSave))
        logLine("could not save the files of commit " + sha + " of " + repoName + ": " + ec.message());
    return {response, fetched};
}

ApiResponse handleGetCommits(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;

    return jsonResponse(200, commitsReply(commits, repoSnap->getConfigFiles()));
}
