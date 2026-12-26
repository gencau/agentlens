#include "code_evolution_handler.h"
#include "analyze.h"
#include "commits_handler.h"

#include "../analytics/code_evolution.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/json/parser.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <vector>

using nlohmann::json;

namespace
{
    // A folder with more docs, lockfiles and config files than this has every commit's files
    // fetched instead (see handleCodeEvolution).
    constexpr size_t MAX_NON_SOURCE_PATHS = 300;

    // How many commits' files one code evolution request may fetch from GitHub. Each is one
    // request; commits seen before come from the cache.
    constexpr int MAX_COMMIT_DETAILS = 200;
    const std::filesystem::path CODE_EVOLUTION_FILENAME = "code.json";
    // Version of code.json; raise it when the results change.
    constexpr int CODE_EVOLUTION_VERSION = 3;

    // The paths of a commit's files.
    std::vector<std::string> filenames(const std::vector<FileChange>& changes)
    {
        std::vector<std::string> paths;
        for (const FileChange& change : changes)
            paths.push_back(change.filename);
        return paths;
    }

    // The time since start, e.g. "1234 ms".
    std::string elapsed(std::chrono::steady_clock::time_point start)
    {
        const auto duration = std::chrono::steady_clock::now() - start;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(duration).count();
        return std::to_string(ms) + " ms";
    }

    // GitHub's answers about each folder, kept between code evolution requests at one commit.
    const std::filesystem::path CODE_FOLDERS_FILENAME = "code-folders.json";

    // What GitHub answered about one folder at one commit. Only final answers are kept.
    struct FolderAnswers
    {
        std::string since;                                   // the answers are for commits after this date
        std::optional<FileCommits> commits;                  // the folder's commits, complete or truncated
        std::optional<std::set<std::string>> touchedOthers;  // the commits that changed its non-source files
    };

    // The folder answers saved for this commit, by folder: empty if none were saved or they
    // were saved with another CODE_EVOLUTION_VERSION.
    // {"version": 3, "folders": {"<folder>": {"since", "commits", "touched_others": [sha, ...]}}}
    std::map<std::string, FolderAnswers> loadFolderAnswers(JsonSnapshotStore& store, const std::string& repoName,
                                                           const std::string& sha)
    {
        std::map<std::string, FolderAnswers> answers;
        std::optional<json> saved = loadCachedResult(store, repoName, sha, CODE_FOLDERS_FILENAME,
                                                     CODE_EVOLUTION_VERSION);
        if (!saved || !saved->contains("folders") || !(*saved)["folders"].is_object())
            return answers;

        const json& folders = (*saved)["folders"];
        for (auto it = folders.begin(); it != folders.end(); ++it)   // it.key() is the folder
        {
            const json& entry = it.value();
            if (!entry.is_object())
                continue;

            FolderAnswers folderAnswers;
            folderAnswers.since = entry.value("since", "");
            if (entry.contains("commits"))
                folderAnswers.commits = FileCommits::from_json(entry.at("commits"));
            if (entry.contains("touched_others") && entry.at("touched_others").is_array())
            {
                std::set<std::string> shas;
                for (const json& touched : entry.at("touched_others"))
                {
                    if (touched.is_string())
                        shas.insert(touched.get<std::string>());
                }
                folderAnswers.touchedOthers = shas;
            }
            answers[it.key()] = folderAnswers;
        }
        return answers;
    }

    // Saves the folder answers for this commit, in the format loadFolderAnswers reads.
    void saveFolderAnswers(JsonSnapshotStore& store, const std::string& repoName, const std::string& sha,
                           const std::map<std::string, FolderAnswers>& answers)
    {
        json folders = json::object();
        for (const auto& [folder, folderAnswers] : answers)
        {
            json entry = {{"since", folderAnswers.since}};
            if (folderAnswers.commits)
                entry["commits"] = *folderAnswers.commits;
            if (folderAnswers.touchedOthers)
                entry["touched_others"] = *folderAnswers.touchedOthers;
            folders[folder] = entry;
        }
        const json toSave = {{"version", CODE_EVOLUTION_VERSION}, {"folders", folders}};
        if (const std::error_code ec = store.saveJson(repoName, sha, CODE_FOLDERS_FILENAME, toSave))
            logLine("could not save the folder answers of " + repoName + ": " + ec.message());
    }
} // namespace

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

    // Timings for the log, to see which step is slow.
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point stepStart = started;

    // When each config file last changed comes from its history.
    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;
    std::vector<CodeScope> found = findCodeScopes(repoSnap->getConfigFiles(), commits);
    logLine("code evolution of " + repoName + ": config file histories in " + elapsed(stepStart));
    stepStart = std::chrono::steady_clock::now();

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
        logLine("code evolution of " + repoName + ": tree of " + std::to_string(repoFiles.size()) +
                " files in " + elapsed(stepStart));
        stepStart = std::chrono::steady_clock::now();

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
        logLine("code evolution of " + repoName + ": source check of " + std::to_string(folderHasSource.size()) +
                " folders in " + elapsed(stepStart));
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
    // GitHub's final answers about each folder are kept between requests (folderAnswers).
    std::map<std::string, FolderAnswers> folderAnswers = loadFolderAnswers(store, repoName, metadata.commitSha);
    bool answersChanged = false;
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

        // Answers saved by an earlier request at this commit hold only for the same date.
        FolderAnswers& saved = folderAnswers[folder.string()];
        if (saved.since != since)
        {
            saved = FolderAnswers{};
            saved.since = since;
        }

        // The folder's commits, from the saved answers or from GitHub.
        FileCommits folderCommits;
        std::string folderCommitsTime = "saved";   // for the log
        if (saved.commits)
            folderCommits = *saved.commits;
        else
        {
            const std::chrono::steady_clock::time_point folderStart = std::chrono::steady_clock::now();
            auto [response, fetched] = getFolderCommitsSince(repoName, metadata.commitSha, folder.string(), since);
            folderCommitsTime = elapsed(folderStart);
            if (!response.ok())
            {
                logLine("stopped fetching code changes of " + repoName + " at '" + folder.string() +
                        "': " + response.error);
                failed = true;
                for (size_t i : indices)
                    scopes[i].complete = false;
                continue;
            }
            folderCommits = std::move(fetched);
            // Complete and truncated lists are final for this commit; an interrupted one isn't.
            if (folderCommits.status != FetchStatus::Interrupted)
            {
                saved.commits = folderCommits;
                answersChanged = true;
            }
        }

        // The commits after since whose files are still unknown. Files fetched before come
        // from the cache.
        const std::chrono::steady_clock::time_point cacheStart = std::chrono::steady_clock::now();
        int fromCache = 0;   // for the log
        std::vector<GitHubCommit> undecided;
        for (const GitHubCommit& commit : folderCommits.commits)
        {
            if (commit.date <= since || filesBySha.count(commit.sha) > 0)
                continue;
            if (auto cached = loadCachedCommitFiles(repoName, commit.sha, store))
            {
                filesBySha[commit.sha] = filenames(*cached);
                ++fromCache;
                continue;
            }
            undecided.push_back(commit);
        }
        const std::string cacheTime = elapsed(cacheStart);

        // The commits that changed something other than source files here. Only needed if
        // some commit is undecided. Unknown without the whole tree, for a folder with too
        // many such files, or if GitHub's answer may miss some commits.
        std::set<std::string> touchedOthers;
        bool othersKnown = false;
        size_t othersCount = 0;            // for the log
        size_t notFullyAnsweredCount = 0;
        std::string touchingTime = "-";
        if (undecided.empty())
            touchingTime = "not needed";
        else if (saved.touchedOthers)
        {
            touchedOthers = *saved.touchedOthers;
            othersKnown = true;
            touchingTime = "saved";
        }
        else if (haveTree)
        {
            const std::vector<std::string> others = nonSourceFiles(folder, repoFiles);
            othersCount = others.size();
            const std::chrono::steady_clock::time_point touchingStart = std::chrono::steady_clock::now();
            if (others.empty())
                othersKnown = true;
            else if (others.size() <= MAX_NON_SOURCE_PATHS)
            {
                auto [othersResponse, shas, notFullyAnswered] = getCommitsTouching(repoName, metadata.commitSha,
                                                                                   others, since);
                othersKnown = othersResponse.ok();
                touchedOthers = shas;
                notFullyAnsweredCount = notFullyAnswered.size();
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
                touchingTime = elapsed(touchingStart);
            }
            // A full answer is final for this commit.
            if (othersKnown)
            {
                saved.touchedOthers = touchedOthers;
                answersChanged = true;
            }
        }

        // The undecided commits: a code change if they didn't touch the non-source files,
        // otherwise their files are fetched.
        const std::chrono::steady_clock::time_point detailsStart = std::chrono::steady_clock::now();
        const int requestsBefore = detailRequests;
        int skippedAtLimit = 0;   // for the log
        std::set<std::string> codeWithoutFiles;
        for (const GitHubCommit& commit : undecided)
        {
            // Changed only source files here: a code change, no need for its files.
            if (othersKnown && touchedOthers.count(commit.sha) == 0)
            {
                codeWithoutFiles.insert(commit.sha);
                continue;
            }

            if (detailRequests >= MAX_COMMIT_DETAILS)
            {
                retryLater = true;   // countCodeChanges marks the files incomplete
                ++skippedAtLimit;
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
        const std::string detailsTime = elapsed(detailsStart);

        for (size_t i : indices)
            countCodeChanges(scopes[i], folderCommits, filesBySha, codeWithoutFiles);
        logLine("code evolution of '" + folder.string() + "' in " + repoName + ": " +
                std::to_string(indices.size()) + " config files, " + std::to_string(codeWithoutFiles.size()) +
                " commits counted without their files");
        logLine("  timings of '" + folder.string() + "': " +
                "folder commits " + folderCommitsTime + " (" + std::to_string(folderCommits.commits.size()) +
                " commits, " + std::string(toString(folderCommits.status)) + "); " +
                "cache " + cacheTime + " (" + std::to_string(fromCache) + " commits); " +
                "touching query " + touchingTime + " (" + std::to_string(othersCount) + " paths, " +
                std::to_string(notFullyAnsweredCount) + " not fully answered); " +
                "commit files " + detailsTime + " (" + std::to_string(detailRequests - requestsBefore) +
                " fetched, " + std::to_string(skippedAtLimit) + " left for later)");
    }
    logLine("code evolution of " + repoName + ": " + std::to_string(scopesByFolder.size()) +
            " folders, " + std::to_string(detailRequests) + " commit file requests, total " + elapsed(started));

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
    // Otherwise the next request continues from GitHub's answers so far.
    else if (answersChanged)
        saveFolderAnswers(store, repoName, metadata.commitSha, folderAnswers);
    return jsonResponse(200, reply);
}
