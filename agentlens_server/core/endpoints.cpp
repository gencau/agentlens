#include "endpoints.h"
#include "analyze.h"

#include "../agentlens_core/agent_configs/config_files.h"
#include "../agentlens_core/analytics/structure.h"
#include "../agentlens_core/json/parser.h"
#include "../github/request.h"
#include "../github/commit.h"
#include "../analytics/drift.h"
#include "../analytics/introductions.h"
#include "../analytics/code_evolution.h"
#include "../analytics/references.h"
#include "../analytics/topics.h"
#include "../snapshot/repo_snapshot.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../utils/time_utils.h"

#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <map>
#include <set>
#include <optional>
#include <vector>
#include <chrono>
#include <cctype>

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
        if (!response.ok())
            return errorResponse(response.responseStatus, response.error);

        GitHubMetadata &metadata = repo.m_metadata;
        response = getBranchHead(repo.m_repoName, metadata.defaultBranch, metadata);
        if (!response.ok())
            return errorResponse(response.responseStatus, response.error);

        return std::nullopt;
    }

    // A snapshot of the branch head, fetched now. nullopt (and logged) if
    // GitHub's committer date can't be read.
    std::optional<RepoSnapshot> newSnapshot(const std::string &repoName, const GitHubMetadata &metadata, bool fetchComplete)
    {
        const auto committerDate = fromIsoUtc(metadata.committerDate);
        if (!committerDate)
        {
            logLine("not saving snapshot of " + repoName + ": unreadable committer date '" +
                    metadata.committerDate + "'");
            return std::nullopt;
        }
        return RepoSnapshot(repoName, metadata.commitSha, std::chrono::system_clock::now(), 
                            *committerDate, fetchComplete);
    }

    // The two save functions cache results on disk. Failures are logged, not returned.
    void saveConfigSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                            ConfigFileCollection collection, bool fetchComplete)
    {
        auto snap = newSnapshot(repoName, metadata, fetchComplete);
        if (!snap)
            return;
        snap->setConfigFileCollection(std::move(collection));

        // TODO: deal with directory that already exists
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveConfigs(*snap))
            logLine("could not save config snapshot of " + repoName + ": " + ec.message());
    }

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

    json analyzeReply(const std::string &repoName, const GitHubMetadata &metadata, bool complete,
                      std::vector<json> files, json analytics)
    {
        json reply;
        reply["repository"] = repoName;
        reply["branch"] = metadata.defaultBranch;
        reply["sha"] = metadata.commitSha;   // the page sends it back to ask about this commit
        reply["complete"] = complete;
        reply["count"] = files.size();
        reply["files"] = std::move(files);
        reply["analytics"] = std::move(analytics);
        return reply;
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

// An error reply: {"error": message}. Always JSON, never HTML: the message may hold user input.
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
    auto [response, repos] = getReposForOwner(owner);
    if (!response.ok() || !repos)
        return errorResponse(response.responseStatus, response.error);

    json reply;
    reply["owner"] = owner;
    reply["complete"] = repos->m_complete;
    reply["repos"] = repos->m_repos;
    return jsonResponse(200, reply);
}

ApiResponse handleAnalyze(const std::string &repoName)
{
    GitHubRepo gitHubRepo;
    if (auto error = fetchBranchHead(repoName, gitHubRepo))
        return *error;

    const GitHubMetadata &metadata = gitHubRepo.m_metadata;

    JsonSnapshotStore store;
    auto repoSnap = store.load(repoName, metadata.commitSha);
    // Classified by older rules: the tree is fetched and classified again below.
    if (repoSnap && !store.isClassifiedByCurrentRules(repoName, metadata.commitSha))
    {
        logLine("snapshot of " + repoName + "@" + metadata.commitSha + " was classified by older rules");
        repoSnap.reset();
    }
    // Made from a truncated tree: analysed again, from the saved tree.json if there is one.
    if (repoSnap && !repoSnap->getFetchComplete())
    {
        logLine("snapshot of " + repoName + "@" + metadata.commitSha + " was made from a truncated tree");
        repoSnap.reset();
    }
    logLine("snapshot cache " + std::string(repoSnap ? "hit" : "miss") + " for " + repoName + "@" + metadata.commitSha);

    ConfigFileCollection collection;
    bool complete = false;

    if (repoSnap.has_value())
    {
        // Snapshot exists, use it (this copies the collection).
        collection = repoSnap->getConfigFiles();
        complete = repoSnap->getFetchComplete();
    }
    else
    {
        // No snapshot: fetch the tree from GitHub, then cache it.
        auto [treeResponse, analyzedRepo] = getAnalyzedRepo(repoName, metadata.commitSha, store);
        if (!treeResponse.ok() || !analyzedRepo)
            return errorResponse(treeResponse.responseStatus, treeResponse.error);

        collection = std::move(analyzedRepo->m_collection);
        complete = analyzedRepo->m_complete;
        saveConfigSnapshot(repoName, metadata, collection, complete);   // takes a copy
    }

    json::array_t configs_json;
    for (const auto &config : collection.getConfigs())
    {
        json configf;
        to_json(configf, config);
        configf["link"] = fileLink(repoName, metadata.commitSha, config.getPath());
        configs_json.push_back(std::move(configf));
    }
    json analytics = analyticsJson(collection);

    return jsonResponse(200, analyzeReply(repoName, metadata, complete,
                                          std::move(configs_json), std::move(analytics)));
}

namespace
{
    // True for a commit sha as GitHub writes it: 40 lowercase hex digits.
    // It becomes part of a folder path, so nothing else may get through.
    bool isCommitSha(const std::string& sha)
    {
        if (sha.size() != 40)
            return false;
        for (char c : sha)
        {
            if (!std::isdigit(static_cast<unsigned char>(c)) && (c < 'a' || c > 'f'))
                return false;
        }
        return true;
    }

    // The snapshot of commit sha, or of the default branch's head if sha is empty. Fills
    // metadata (commit sha and committer date) and snap; returns the error reply if there is none.
    std::optional<ApiResponse> loadSnapshot(const std::string& repoName, const std::string& sha,
                                            JsonSnapshotStore& store, GitHubMetadata& metadata,
                                            std::optional<RepoSnapshot>& snap)
    {
        if (sha.empty())
        {
            GitHubRepo gitHubRepo;
            if (auto error = fetchBranchHead(repoName, gitHubRepo))
                return *error;
            metadata = gitHubRepo.m_metadata;
        }
        else if (isCommitSha(sha))
            metadata.commitSha = sha;
        else
            return errorResponse(400, "invalid 'sha' param");

        snap = store.load(repoName, metadata.commitSha);
        if (!snap)
            return errorResponse(404, "No analysis of " + repoName + " at commit " + metadata.commitSha.substr(0, 7) +
                                 ". Analyze the repository again.");
        metadata.committerDate = toIsoUtc(snap->getCommitterDate());
        return std::nullopt;
    }

    // The files that differ between two commits of the same branch, whichever is newer.
    // nullopt if the commits are on diverging lines or there are too many changes to list.
    std::tuple<GitHubResponse, std::optional<std::set<std::string>>> changedBetween(const std::string& repoName,
                                                                                  const std::string& a,
                                                                                  const std::string& b)
    {
        auto [response, changed] = getChangedFiles(repoName, a, b);
        if (!response.ok() || changed)
            return {response, changed};
        return getChangedFiles(repoName, b, a);
    }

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

    // The files a commit changed, if they were fetched before; nullopt otherwise.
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

    // The paths of a commit's files.
    std::vector<std::string> filenames(const std::vector<FileChange>& changes)
    {
        std::vector<std::string> paths;
        for (const FileChange& change : changes)
            paths.push_back(change.filename);
        return paths;
    }

    // The files a commit changed: from the cache, or from GitHub (then cached).
    // Cached as {"files": [{"filename", "status", "previous_filename"}]}.
    // requests counts the requests sent to GitHub: a cached commit costs none.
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

    // The config files' histories for this snapshot: the cached ones, with any file never
    // fetched or interrupted fetched now (and the cache updated). Fills commits; returns
    // an error reply only when there is nothing at all to show.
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

    // True if some config file's history still has to be fetched again.
    bool hasInterrupted(const CommitCollection& commits)
    {
        for (const auto& [path, file] : commits.getFiles())
        {
            if (file.status == FetchStatus::Interrupted)
                return true;
        }
        return false;
    }

    // A folder with more docs, lockfiles and config files than this has every commit's files
    // fetched instead (see handleCodeEvolution).
    constexpr size_t MAX_NON_SOURCE_PATHS = 300;

    // How many commits' files one code evolution request may fetch from GitHub. Each is one
    // request; commits seen before come from the cache.
    constexpr int MAX_COMMIT_DETAILS = 200;
    const std::filesystem::path CODE_EVOLUTION_FILENAME = "code.json";
    // Version of code.json; raise it when the results change.
    constexpr int CODE_EVOLUTION_VERSION = 3;

    // A result saved before for this commit, if it was saved with the given version.
    std::optional<json> loadCachedResult(JsonSnapshotStore& store, const std::string& repoName,
                                         const std::string& sha, const std::filesystem::path& filename,
                                         int version)
    {
        auto cached = store.loadJson(repoName, sha, filename);
        if (!cached || cached->value("version", 0) != version)
            return std::nullopt;   // never saved, or saved by older rules
        return cached;
    }
} // namespace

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

ApiResponse handleCodeEvolution(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    // Computed before for this sha, by the same rules.
    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, CODE_EVOLUTION_FILENAME,
                                       CODE_EVOLUTION_VERSION))
        return jsonResponse(200, *cached);

    // When each config file last changed comes from its history.
    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;
    std::vector<CodeScope> found = findCodeScopes(repoSnap->getConfigFiles(), commits);

    // Leave out the files applying to a folder without a single source file. This needs
    // the whole tree: if it can't be fetched, or GitHub cut it off, every file is kept.
    std::vector<CodeScope> scopes;
    json noSource = json::array();
    std::vector<std::string> repoFiles;
    auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
    const bool haveTree = treeResponse.ok() && treeComplete;
    if (haveTree)
    {
        for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
            repoFiles.push_back(file.path.string());

        std::map<std::filesystem::path, bool> folderHasSource;   // checked once per folder
        for (const CodeScope& scope : found)
        {
            if (folderHasSource.count(scope.folder) == 0)
                folderHasSource[scope.folder] = hasSourceFiles(scope.folder, repoFiles);

            if (folderHasSource[scope.folder])
                scopes.push_back(scope);
            else
                noSource.push_back(scope.config.string());
        }
    }
    else
    {
        if (!treeResponse.ok())
            logLine("could not get the tree of " + repoName + " for code evolution: " + treeResponse.error);
        scopes = found;
    }

    // The config files applying to the same folder share its commits: they are fetched once,
    // since the oldest of those files' changes, and each file counts the ones after its own.
    std::map<std::filesystem::path, std::vector<size_t>> scopesByFolder;   // folder -> indices in scopes
    for (size_t i = 0; i < scopes.size(); ++i)
        scopesByFolder[scopes[i].folder].push_back(i);

    // For each folder: the commits to it since then. A commit counts if it changed a source
    // file there. Commits known not to touch the folder's docs, lockfiles or config files
    // count without their files; the others have their files fetched (or read from the cache).
    CommitFiles filesBySha;
    int detailRequests = 0;
    bool failed = false;     // GitHub stopped answering: keep what we have, don't ask again
    bool retryLater = false; // something was left for the next request (see the save below)
    for (const auto& [folder, indices] : scopesByFolder)
    {
        if (failed)
        {
            for (size_t i : indices)
                scopes[i].complete = false;
            continue;
        }

        std::string since = scopes[indices.front()].lastConfigChange;
        for (size_t i : indices)
            since = std::min(since, scopes[i].lastConfigChange);

        auto [response, folderCommits] = getFolderCommitsSince(repoName, metadata.commitSha,
                                                               folder.string(), since);
        if (!response.ok())
        {
            logLine("stopped fetching code changes of " + repoName + " at '" + folder.string() +
                    "': " + response.error);
            failed = true;
            for (size_t i : indices)
                scopes[i].complete = false;
            continue;
        }

        // The commits that changed something other than source files here. Unknown without
        // the whole tree, for a folder with too many such files, or if GitHub's answer may
        // miss some commits.
        std::set<std::string> touchedOthers;
        bool othersKnown = false;
        if (haveTree)
        {
            const std::vector<std::string> others = nonSourceFiles(folder, repoFiles);
            if (others.empty())
                othersKnown = true;
            else if (others.size() <= MAX_NON_SOURCE_PATHS)
            {
                auto [othersResponse, shas, notFullyAnswered] = getCommitsTouching(repoName, metadata.commitSha,
                                                                                   others, since);
                othersKnown = othersResponse.ok();
                touchedOthers = shas;
                // A file changed more often than one GraphQL answer holds: its commits are
                // listed page by page instead.
                for (const std::string& path : notFullyAnswered)
                {
                    if (!othersKnown)
                        break;
                    auto [pathResponse, pathCommits] = getFolderCommitsSince(repoName, metadata.commitSha, path, since);
                    othersKnown = pathResponse.ok() && pathCommits.isComplete();
                    for (const GitHubCommit& commit : pathCommits.commits)
                        touchedOthers.insert(commit.sha);
                }
                if (!othersKnown)
                    logLine("fetching every commit's files for '" + folder.string() + "' of " + repoName +
                            ": could not tell which commits changed its docs");
            }
        }

        std::set<std::string> codeWithoutFiles;
        for (const GitHubCommit& commit : folderCommits.commits)
        {
            if (commit.date <= since || filesBySha.count(commit.sha) > 0)
                continue;

            // Fetched before: its files come from the cache.
            if (auto cached = loadCachedCommitFiles(repoName, commit.sha, store))
            {
                filesBySha[commit.sha] = filenames(*cached);
                continue;
            }
            // Changed only source files here: a code change, no need for its files.
            if (othersKnown && touchedOthers.count(commit.sha) == 0)
            {
                codeWithoutFiles.insert(commit.sha);
                continue;
            }

            if (detailRequests >= MAX_COMMIT_DETAILS)
            {
                retryLater = true;   // countCodeChanges marks the files incomplete
                continue;
            }
            auto [filesResponse, files] = getCommitFilesCached(repoName, commit.sha, store, detailRequests);
            if (!filesResponse.ok())
            {
                logLine("stopped fetching commit files of " + repoName + " at " + commit.sha + ": " +
                        filesResponse.error);
                failed = true;
                break;
            }
            filesBySha[commit.sha] = filenames(files);
        }
        if (folderCommits.status == FetchStatus::Interrupted)
            retryLater = true;   // a page failed: the next request may get it

        for (size_t i : indices)
            countCodeChanges(scopes[i], folderCommits, filesBySha, codeWithoutFiles);
        logLine("code evolution of '" + folder.string() + "' in " + repoName + ": " +
                std::to_string(indices.size()) + " config files, " + std::to_string(codeWithoutFiles.size()) +
                " commits counted without their files");
    }

    json reply;
    reply["version"] = CODE_EVOLUTION_VERSION;
    json files = json::array();
    for (const CodeScope& scope : scopes)
    {
        json entry = scope;
        entry["link"] = fileLink(repoName, metadata.commitSha, scope.config);
        files.push_back(entry);
    }
    reply["files"] = files;
    reply["no_source"] = noSource;   // the config files left out
    bool complete = true;
    for (const CodeScope& scope : scopes)
        complete = complete && scope.complete;
    reply["complete"] = complete;

    // Saved unless a later request would get further: after MAX_COMMIT_DETAILS, a failure
    // or an interrupted history.
    if (!retryLater && !failed && !hasInterrupted(commits))
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, CODE_EVOLUTION_FILENAME, reply))
            logLine("could not save code evolution of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}

namespace
{
    // How many paths one references request may look up in the history. A later request
    // carries on with the rest (see loadPathHistory).
    constexpr size_t MAX_HISTORY_PATHS = 400;
    // How many commits' files one references request may fetch to tell a rename from a
    // deletion. Each is one request; commits seen before come from the cache.
    constexpr int MAX_RENAME_REQUESTS = 100;
    const std::filesystem::path PATH_HISTORY_FILENAME = "path-history.json";

    // path -> the last commit that changed it, nullopt if none ever did.
    using LastCommits = std::map<std::string, std::optional<GitHubCommit>>;
    // Larger configuration files (in bytes) are not read for references.
    constexpr std::uintmax_t MAX_REFERENCE_FILE_SIZE = 256 * 1024;
    const std::filesystem::path REFERENCES_FILENAME = "refs.json";
    // Version of refs.json; raise it when the results change.
    constexpr int REFERENCES_VERSION = 2;

    // Markdown configuration files: the ones whose text names paths for a reader.
    // Symlinks and files over MAX_REFERENCE_FILE_SIZE are skipped.
    bool hasReferences(const ConfigFile& file)
    {
        if (file.isSymlink() || file.getSize() > MAX_REFERENCE_FILE_SIZE)
            return false;
        const std::string extension = file.getPath().extension().string();
        return extension == ".md" || extension == ".mdc" || file.getFilename() == ".cursorrules";
    }

    // A config file's text, from the blob cache or from GitHub (then cached). nullopt if
    // there is no blob sha, or GitHub didn't answer: then failed is set and later files
    // aren't asked for.
    std::optional<std::string> readConfigText(const std::string& repoName, const std::string& path,
                                              const std::string& blobSha, JsonSnapshotStore& store, bool& failed)
    {
        if (blobSha.empty())
            return std::nullopt;
        if (auto cached = store.loadBlob(repoName, blobSha))
            return cached;
        if (failed)
            return std::nullopt;

        auto [response, fetched] = getBlobText(repoName, blobSha);
        if (!response.ok())
        {
            logLine("stopped reading config files of " + repoName + " at " + path + ": " + response.error);
            failed = true;
            return std::nullopt;
        }
        if (const std::error_code ec = store.saveBlob(repoName, blobSha, fetched))
            logLine("could not save blob " + blobSha + " of " + repoName + ": " + ec.message());
        return fetched;
    }

    // The date of a config file's newest commit, "" if its history is unknown.
    std::string lastChangeOf(const CommitCollection& commits, const std::string& path)
    {
        auto file = commits.getFiles().find(path);
        if (file == commits.getFiles().end() || file->second.commits.empty())
            return "";
        return file->second.commits.front().date;   // newest first
    }

    // Where path went in a commit that renamed it: the new name of a file, or the new
    // name of a folder ("src/utils" -> "lib/utils" when "src/utils/a.ts" became
    // "lib/utils/a.ts"). "" if the commit deleted it.
    std::string renamedTo(const std::string& path, const std::vector<FileChange>& changes)
    {
        for (const FileChange& change : changes)
        {
            if (change.status != "renamed")
                continue;
            if (change.previousFilename == path)
                return change.filename;

            const std::string folder = path + "/";
            if (change.previousFilename.compare(0, folder.size(), folder) != 0)
                continue;
            // The part below the folder stays the same; what's before it is the new folder.
            const std::string below = change.previousFilename.substr(path.size());
            if (change.filename.size() > below.size() &&
                change.filename.compare(change.filename.size() - below.size(), below.size(), below) == 0)
                return change.filename.substr(0, change.filename.size() - below.size());
        }
        return "";
    }

    // True if a commit between two snapshots changed path: the file itself, or for a
    // folder, a file under it. changed holds the changed files (see getChangedFiles).
    bool isChanged(const std::string& path, const std::set<std::string>& changed)
    {
        if (changed.count(path) > 0)
            return true;
        // In a sorted set, the files under "src/a/" come right after "src/a/".
        const std::string folder = path + "/";
        auto next = changed.lower_bound(folder);
        return next != changed.end() && next->compare(0, folder.size(), folder) == 0;
    }

    // The last commits of the paths looked up before that still hold at commit sha (paths
    // changed since are left out). Empty if the two commits can't be compared (see changedBetween).
    // Saved as {"sha": <commit the answers hold at>, "paths": {"<path>": {"sha", "date"} or null}}.
    LastCommits loadPathHistory(const std::string& repoName, const std::string& sha, JsonSnapshotStore& store)
    {
        LastCommits known;
        const auto saved = store.loadRepoJson(repoName, PATH_HISTORY_FILENAME);
        if (!saved || !saved->contains("sha") || !(*saved)["sha"].is_string() ||
            !saved->contains("paths") || !(*saved)["paths"].is_object())
            return known;

        const std::string savedSha = (*saved)["sha"].get<std::string>();
        std::set<std::string> changed;
        if (savedSha != sha)
        {
            auto [response, changedFiles] = changedBetween(repoName, savedSha, sha);
            if (!response.ok() || !changedFiles)
                return known;   // start over
            changed = *changedFiles;
        }

        for (const auto& [path, commit] : (*saved)["paths"].items())
        {
            if (isChanged(path, changed))
                continue;   // asked again
            if (commit.is_null())
                known[path] = std::nullopt;
            else if (commit.is_object() && commit["sha"].is_string() && commit["date"].is_string())
                known[path] = GitHubCommit{commit["sha"].get<std::string>(), commit["date"].get<std::string>()};
        }
        return known;
    }

    void savePathHistory(const std::string& repoName, const std::string& sha, const LastCommits& known,
                         JsonSnapshotStore& store)
    {
        json paths = json::object();
        for (const auto& [path, commit] : known)
            paths[path] = commit ? json{{"sha", commit->sha}, {"date", commit->date}} : json(nullptr);
        if (const std::error_code ec = store.saveRepoJson(repoName, PATH_HISTORY_FILENAME,
                                                          json{{"sha", sha}, {"paths", paths}}))
            logLine("could not save the path history of " + repoName + ": " + ec.message());
    }

    // Fills in when a moved or missing reference broke, from the paths' last commits: the
    // newest commit that changed one of the paths it could name, and whether that commit
    // renamed it. If none was ever on the branch, the reference becomes Unknown. Left
    // unchecked (historyChecked false) if a path wasn't looked up. Returns false if a
    // request failed.
    bool fillBreakage(const std::string& repoName, CheckedReference& checked, const LastCommits& lastCommits,
                      int& requests, JsonSnapshotStore& store)
    {
        for (const std::string& path : checked.lookedFor)
        {
            auto known = lastCommits.find(path);
            if (known == lastCommits.end())
                return true;   // not looked up
            if (!known->second)
                continue;      // never on this branch under that name: try the next one

            const GitHubCommit& commit = *known->second;
            if (requests >= MAX_RENAME_REQUESTS)
                return true;   // can't tell a rename from a deletion: left unchecked
            auto [filesResponse, changes] = getCommitFilesCached(repoName, commit.sha, store, requests);
            if (!filesResponse.ok())
            {
                logLine("could not get the files of " + commit.sha + " in " + repoName + ": " + filesResponse.error);
                return false;
            }
            checked.breakage = Breakage{path, commit.sha, commit.date, renamedTo(path, changes)};
            checked.historyChecked = true;
            return true;
        }
        // No candidate was ever on this branch: nothing broke.
        checked.historyChecked = true;
        checked.status = ReferenceStatus::Unknown;
        checked.movedTo.clear();
        return true;
    }

    // One configuration file's part of the reply, while its references are checked.
    struct FileReferences
    {
        json entry;                                // path, link, last_change
        bool read = false;                         // false if its text couldn't be fetched
        std::vector<CheckedReference> references;
    };

    bool isBroken(const CheckedReference& checked)
    {
        return checked.status == ReferenceStatus::Moved || checked.status == ReferenceStatus::Missing;
    }

    // {"found": 3, "moved": 1, "missing": 0, "no_match": 0, "unknown": 2}
    json referenceCounts(const std::vector<CheckedReference>& references)
    {
        json counts = {{"found", 0}, {"moved", 0}, {"missing", 0}, {"no_match", 0}, {"unknown", 0}};
        for (const CheckedReference& checked : references)
        {
            const std::string status(toString(checked.status));
            counts[status] = counts[status].get<int>() + 1;
        }
        return counts;
    }
} // namespace

ApiResponse handleReferences(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    // Computed before for this sha, by the same rules.
    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, REFERENCES_FILENAME,
                                       REFERENCES_VERSION))
        return jsonResponse(200, *cached);

    // The histories give each config file's last change.
    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;

    // References are checked against every file of the repository.
    auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
    if (!treeResponse.ok())
        return errorResponse(treeResponse.responseStatus, "Could not get the files of " + repoName + ": " +
                             treeResponse.error);
    std::vector<std::string> repoFiles;
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
    {
        repoFiles.push_back(file.path.string());
        blobShas[file.path.string()] = file.blobSha;
    }
    const RepoTree tree(repoFiles);

    // First every file's references, checked against the tree. The paths of the broken ones
    // are then looked up in the history all at once.
    bool failed = false;   // GitHub stopped answering: keep what we have, don't ask again
    std::vector<FileReferences> results;
    std::set<std::string> toLookUp;
    for (const ConfigFile& config : repoSnap->getConfigFiles().getConfigs())
    {
        if (!hasReferences(config))
            continue;
        const std::string path = config.getPath().string();

        FileReferences result;
        result.entry["path"] = path;
        result.entry["link"] = fileLink(repoName, metadata.commitSha, config.getPath());
        result.entry["last_change"] = lastChangeOf(commits, path);

        // Snapshots saved before blob shas were kept get theirs from the tree.
        const std::string blobSha = config.getBlobSha().empty() ? blobShas[path] : config.getBlobSha();
        const std::optional<std::string> text = readConfigText(repoName, path, blobSha, store, failed);

        if (text)
        {
            result.read = true;
            for (const Reference& reference : findReferences(*text))
            {
                CheckedReference checked = checkReference(reference, config.getPath(), tree);
                // Tree cut off by GitHub: anything but "found" becomes unknown.
                if (!treeComplete && checked.status != ReferenceStatus::Found)
                {
                    checked.status = ReferenceStatus::Unknown;
                    checked.lookedFor.clear();
                    checked.movedTo.clear();
                }
                if (isBroken(checked))
                    toLookUp.insert(checked.lookedFor.begin(), checked.lookedFor.end());
                result.references.push_back(checked);
            }
        }
        results.push_back(result);
    }

    // When each broken path went: the last commit that changed it. Answers from earlier
    // requests that still hold are reused; only the other paths are asked.
    LastCommits lastCommits = loadPathHistory(repoName, metadata.commitSha, store);
    std::vector<std::string> paths;
    for (const std::string& path : toLookUp)
    {
        if (lastCommits.count(path) == 0 && paths.size() < MAX_HISTORY_PATHS)
            paths.push_back(path);
    }
    if (!paths.empty() && !failed)
    {
        auto [historyResponse, found] = getLastCommits(repoName, metadata.commitSha, paths);
        if (!historyResponse.ok())
        {
            logLine("stopped looking up reference history of " + repoName + ": " + historyResponse.error);
            failed = true;
        }
        for (const auto& [path, commit] : found)
            lastCommits[path] = commit;   // what was answered is kept, even after a failure
        logLine("looked up " + std::to_string(found.size()) + " of " + std::to_string(paths.size()) +
                " paths in the history of " + repoName);
    }
    savePathHistory(repoName, metadata.commitSha, lastCommits, store);

    int renameRequests = 0;
    json files = json::array();
    for (FileReferences& result : results)
    {
        bool complete = result.read;
        for (CheckedReference& checked : result.references)
        {
            if (!isBroken(checked))
                continue;
            if (!failed && !fillBreakage(repoName, checked, lastCommits, renameRequests, store))
                failed = true;
            // Incomplete if we don't know when a broken reference broke.
            complete = complete && checked.historyChecked;
        }
        result.entry["complete"] = complete;
        result.entry["references"] = result.references;
        result.entry["counts"] = referenceCounts(result.references);
        files.push_back(result.entry);
    }

    json reply;
    reply["version"] = REFERENCES_VERSION;
    reply["files"] = files;
    reply["tree_complete"] = treeComplete;
    bool complete = treeComplete;
    for (const json& file : files)
        complete = complete && file["complete"].get<bool>();
    reply["complete"] = complete;

    // Saved only when everything was checked, with no failure or interrupted history.
    if (complete && !failed && !hasInterrupted(commits))
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, REFERENCES_FILENAME, reply))
            logLine("could not save references of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}

namespace
{
    const std::filesystem::path TOPICS_FILENAME = "topics.json";
    // Version of topics.json; raise it when the results change.
    constexpr int TOPICS_VERSION = 2;
    // How many of the headings that matched no topic the reply lists, most frequent first.
    constexpr size_t MAX_UNCLASSIFIED = 40;

    // The context files written in Markdown (CLAUDE.md, AGENTS.md, copilot-instructions.md, ...):
    // symlinks are skipped, as for references.
    bool hasTopics(const ConfigFile& file)
    {
        return file.getType() == ConfigType::Context && hasReferences(file);
    }

    // For sorting the unclassified headings: the most frequent first, then by name.
    bool moreFrequent(const std::pair<std::string, int>& a, const std::pair<std::string, int>& b)
    {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    }
} // namespace

ApiResponse handleTopics(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    // Computed before for this sha, by the same rules.
    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, TOPICS_FILENAME, TOPICS_VERSION))
        return jsonResponse(200, *cached);

    json counts = json::object();   // topic -> how many files talk about it
    for (Topic topic : allTopics())
        counts[std::string(toString(topic))] = 0;

    bool failed = false;   // GitHub stopped answering: keep what we have, don't ask again
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    bool treeFetched = false;
    std::map<std::string, int> unclassified;       // cleaned heading -> how many times it was seen
    int filesRead = 0;
    int withoutHeadings = 0;
    json files = json::array();
    for (const ConfigFile& config : repoSnap->getConfigFiles().getConfigs())
    {
        if (!hasTopics(config))
            continue;
        const std::string path = config.getPath().string();

        // Snapshots saved before blob shas were kept get theirs from the tree, fetched once.
        std::string blobSha = config.getBlobSha();
        if (blobSha.empty() && !treeFetched)
        {
            treeFetched = true;
            auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
            if (treeResponse.ok())
            {
                for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
                    blobShas[file.path.string()] = file.blobSha;
            }
        }
        if (blobSha.empty())
            blobSha = blobShas[path];

        const std::optional<std::string> text = readConfigText(repoName, path, blobSha, store, failed);
        json entry;
        if (text)
        {
            const FileTopics topics = findTopics(*text);
            entry = topics;
            ++filesRead;
            if (topics.headings.empty())
                ++withoutHeadings;
            for (Topic topic : topics.topics)
            {
                const std::string name(toString(topic));
                counts[name] = counts[name].get<int>() + 1;
            }
            for (const ClassifiedHeading& classified : topics.headings)
            {
                if (classified.topics.empty())
                    ++unclassified[cleanHeading(classified.heading.text)];
            }
        }
        entry["path"] = path;
        entry["link"] = fileLink(repoName, metadata.commitSha, config.getPath());
        entry["read"] = text.has_value();
        files.push_back(entry);
    }

    // The headings no word list knows, most frequent first.
    std::vector<std::pair<std::string, int>> missed(unclassified.begin(), unclassified.end());
    std::sort(missed.begin(), missed.end(), moreFrequent);
    if (missed.size() > MAX_UNCLASSIFIED)
        missed.resize(MAX_UNCLASSIFIED);
    json unclassifiedJson = json::array();
    for (const auto& [heading, count] : missed)
        unclassifiedJson.push_back(json{{"heading", heading}, {"count", count}});

    json reply;
    reply["version"] = TOPICS_VERSION;
    reply["files"] = files;
    reply["counts"] = counts;
    reply["files_read"] = filesRead;
    reply["without_headings"] = withoutHeadings;
    reply["unclassified"] = unclassifiedJson;
    const bool complete = filesRead == static_cast<int>(files.size());
    reply["complete"] = complete;

    // Saved when every file was read: a later request reads the others.
    if (complete)
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, TOPICS_FILENAME, reply))
            logLine("could not save topics of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}
