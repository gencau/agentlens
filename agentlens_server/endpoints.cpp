#include "endpoints.h"

#include "../agentlens_core/agent_configs/config_files.h"
#include "../agentlens_core/analytics/structure.h"
#include "../agentlens_core/json/parser.h"
#include "github/request.h"
#include "github/commit.h"
#include "snapshot/repo_snapshot.h"
#include "snapshot/store.h"
#include "logging/logging.h"
#include "../utils/time_utils.h"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <vector>
#include <chrono>

using nlohmann::json;

namespace
{
    ApiResponse jsonResponse(int status, const json &body)
    {
        return {status, body.dump(), "application/json"};
    }

    std::string fileLink(const std::string &repoName, const std::string &ref,
                         const std::filesystem::path &path)
    {
        return "https://github.com/" + repoName + "/blob/" + ref + "/" + path.string();
    }

    // {"Context": {...}, "Skill": {...}} from a per-type stats map.
    template <typename Stats>
    json byTypeJson(const std::map<ConfigType, Stats> &statsByType)
    {
        json j = json::object();
        for (const auto &[type, stats] : statsByType)
            j[toString(type)] = stats;
        return j;
    }

    // Overall and per-type analytics for the "analytics" part of the reply.
    json analyticsJson(const ConfigFileCollection &collection)
    {
        const Structural structure(collection);
        return {
            {"size", structure.getSizeStats()},
            {"location", structure.getLocationStats()},
            {"size_by_type", byTypeJson(structure.getSizeByType())},
            {"location_by_type", byTypeJson(structure.getLocationByType())},
        };
    }

    // Fills repo with the repository's metadata and its default branch's head
    // commit (sha and committer date). Returns the error reply if a request
    // fails, nullopt on success.
    std::optional<ApiResponse> fetchBranchHead(const std::string &repoName, GitHubRepo &repo)
    {
        GitHubResponse response = getGitHubRepo(repoName, repo);
        if (response.responseStatus != 200)
            return errorResponse(response.responseStatus, response.error);

        GitHubMetadata &metadata = repo.m_metadata;
        response = getBranchHead(repo.m_repoName, metadata.defaultBranch, metadata);
        if (response.responseStatus != 200)
            return errorResponse(response.responseStatus, response.error);

        return std::nullopt;
    }

    // A snapshot of the branch head, fetched now. nullopt (and logged) if
    // GitHub's committer date can't be read.
    std::optional<RepoSnapshot> newSnapshot(const std::string &repoName, const GitHubMetadata &metadata)
    {
        const auto committerDate = fromIsoUtc(metadata.committerDate);
        if (!committerDate)
        {
            logLine("not saving snapshot of " + repoName + ": unreadable committer date '" +
                    metadata.committerDate + "'");
            return std::nullopt;
        }
        return RepoSnapshot(repoName, metadata.commitSha, std::chrono::system_clock::now(), *committerDate);
    }

    // The two save functions cache results on disk. Failures are logged rather
    // than returned: the GitHub requests succeeded, so the user still gets results.
    void saveConfigSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                            ConfigFileCollection collection)
    {
        auto snap = newSnapshot(repoName, metadata);
        if (!snap)
            return;
        snap->setConfigFileCollection(std::move(collection));

        // TODO: deal with directory that already exists
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveConfigs(*snap))
            logLine("could not save config snapshot of " + repoName + ": " + ec.message());
    }

    void saveCommitsSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                             std::vector<GitHubCommit> commits)
    {
        auto snap = newSnapshot(repoName, metadata);
        if (!snap)
            return;
        snap->setCommits(std::move(commits));

        // TODO: Check that directory exists here
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveCommits(*snap))
            logLine("could not save commits snapshot of " + repoName + ": " + ec.message());
    }

    json analyzeReply(const std::string &repoName, const std::string &branch, bool complete,
                      std::vector<json> files, json analytics)
    {
        json reply;
        reply["repository"] = repoName;
        reply["branch"] = branch;
        reply["complete"] = complete;
        reply["count"] = files.size();
        reply["files"] = std::move(files);
        reply["analytics"] = std::move(analytics);
        return reply;
    }

    // {"commits": {"<sha>": "<date>", ...}}
    json commitsReply(const std::vector<GitHubCommit> &commits)
    {
        json bySha = json::object();
        for (const auto &commit : commits)
            bySha[commit.sha] = commit.date;
        return {{"commits", std::move(bySha)}};
    }
} // namespace

// Use JSON for errors: messages can contain the repo name the
// user typed, which must not be rendered as markup by a browser.
ApiResponse errorResponse(int status, const std::string &message)
{
    return jsonResponse(status, json{{"error", message}});
}

ApiResponse handleHealth()
{
    return jsonResponse(200, json{{"status", 200}});
}

ApiResponse handleRepos(const std::string &owner)
{
    auto [repos, metadata] = getReposForOwner(owner);
    if (metadata.responseStatus != 200)
        return errorResponse(metadata.responseStatus, metadata.error);

    json reply;
    reply["owner"] = owner;
    reply["complete"] = metadata.complete;
    reply["repos"] = repos;
    return jsonResponse(200, reply);
}

ApiResponse handleAnalyze(const std::string &repoName)
{
    GitHubRepo gitHubRepo;
    if (auto error = fetchBranchHead(repoName, gitHubRepo))
        return *error;

    JsonSnapshotStore store;
    auto repoSnap = store.load(repoName, gitHubRepo.m_metadata.commitSha);
    if (repoSnap.has_value())
    {
        json configs_json;
        to_json(configs_json, repoSnap->getConfigFiles().getConfigs());
        json analytics = analyticsJson(repoSnap->getConfigFiles());
        return jsonResponse(200, analyzeReply(repoName, gitHubRepo.m_metadata.defaultBranch, true, // TODO: save this flag
                                              std::move(configs_json), std::move(analytics)));
    }

    const GitHubMetadata &metadata = gitHubRepo.m_metadata;
    const std::string &defaultBranch = metadata.defaultBranch;

    auto [treeResponse, treeMetadata] = getGitHubTree(gitHubRepo.m_repoName, metadata.commitSha);
    if (treeResponse.responseStatus != 200)
        return errorResponse(treeResponse.responseStatus, "Could not get tree for repository " +
                                                          repoName + ": " + treeResponse.error);

    // Permalinks to this exact commit when we have its SHA, otherwise to the branch.
    const std::string ref = treeMetadata.commitSha.empty() ? defaultBranch : treeMetadata.commitSha;

    std::vector<json> agentConfigs;
    ConfigFileCollection collection;
    for (const auto &file : parseFilesFromJson(treeResponse.body))
    {
        auto type = classifyConfig(file.path);
        if (!type)
            continue;

        if (!file.optSize)
        {
            logLine("skipping " + file.path.string() + " in " + repoName + ": no size in tree");
            continue;
        }

        ConfigFile cfgFile(file.path, *type, *file.optSize);
        json entry = cfgFile;
        entry["link"] = fileLink(repoName, ref, file.path);
        agentConfigs.push_back(std::move(entry));
        collection.addConfig(cfgFile);
    }

    // Analytics first: saving the snapshot takes the collection.
    json analytics = analyticsJson(collection);
    saveConfigSnapshot(repoName, metadata, std::move(collection));

    return jsonResponse(200, analyzeReply(repoName, defaultBranch, treeResponse.complete,
                                          std::move(agentConfigs), std::move(analytics)));
}

ApiResponse handleGetCommits(const std::string& repoName)
{
    GitHubRepo gitHubRepo;
    if (auto error = fetchBranchHead(repoName, gitHubRepo))
        return *error;

    const GitHubMetadata &metadata = gitHubRepo.m_metadata;

    // load commits if available
    JsonSnapshotStore store;
    auto repoSnap = store.load(repoName, gitHubRepo.m_metadata.commitSha);
    if (repoSnap.has_value())
    {
        json reply = commitsReply(repoSnap->getCommits());
        return jsonResponse(200, reply);
    }

    // For each agent configuration file, get the list of commits between
    // today - 180 days and today.
    std::vector<GitHubCommit> commits;
    GitHubResponse response = getGitHubCommits(repoName, metadata.commitSha, commits);
    if (response.responseStatus != 200)
        return errorResponse(response.responseStatus, "Could not get commits for repository " +
                                                      repoName + ": " + response.error);

    // Reply first: saving the snapshot takes the commits.
    json reply = commitsReply(commits);
    saveCommitsSnapshot(repoName, metadata, std::move(commits));

    return jsonResponse(200, reply);
}
