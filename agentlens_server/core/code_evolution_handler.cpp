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
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>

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

    // Multi-threaded fetch settings
    constexpr int GITHUB_WORKERS = 3;

    // GitHub's answers about each folder, kept between code evolution requests at one commit.
    const std::filesystem::path CODE_FOLDERS_FILENAME = "code-folders.json";

    // What GitHub answered about one folder at one commit. Only final answers are kept.
    struct FolderAnswers
    {
        std::string since;                                   // the answers are for commits after this date
        std::optional<FileCommits> commits;                  // the folder's commits, complete or truncated
        std::optional<std::set<std::string>> touchedOthers;  // the commits that changed its non-source files
    };

    // Intermediate info gathered about a folder's history.
    // Used by multi-threaded fetching.
    struct FolderWork
    {
        std::filesystem::path folder;
        std::vector<size_t> indices;            // its scopes
        std::string since;
        FileCommits commits;
        std::set<std::string> touchedOthers;
        bool othersKnown = false;
        std::vector<GitHubCommit> undecided;
        std::set<std::string> codeWithoutFiles;
        int skippedAtLimit = 0;
        // the following are used for logging
        std::string folderCommitsTime;
        std::string cacheTime;
        std::string touchingTime;
        int fromCache = 0;
        int othersCount = 0;
        int notFullyAnsweredCount = 0;
    };

    struct CommitFilesWork
    {
        // Inputs: only read when threads run
        const std::string* pRepoName = nullptr;
        JsonSnapshotStore* pStore = nullptr;
        std::vector<std::string> shas;

        // Results, written by each thread in their assigned slots
        std::vector<std::vector<std::string>> files; // the paths shas[i] changed
        std::vector<char> fetched; // 1 once files[i] is set

        // Shared and written by each thread
        std::atomic<size_t> next{0}; // next commit to pick
        std::atomic<bool> failed {false}; // if failed, stop work
        std::mutex errorMutex; // error guard
        std::string error;
    };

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

    void fetchCommitFilesWorker(CommitFilesWork& work)
    {
        while(!work.failed)
        {
            // returns the old value and adds one (thread safe)
            const size_t i = work.next.fetch_add(1);
            if (i >= work.shas.size())
                break; // we're done here

            int requests = 0; // for this thread only
            auto[response, changes] = getCommitFilesCached(*work.pRepoName, work.shas[i],
                                                           *work.pStore, requests);
            if (!response.ok())
            {
                work.failed = true;
                std::lock_guard<std::mutex> lock(work.errorMutex);
                if (work.error.empty())
                    work.error = response.error;
                break;
            }
            work.files[i] = filenames(changes);
            work.fetched[i] = 1;
        }
    }

    void fetchCommitFilesInParallel(CommitFilesWork& work)
    {
        work.files.resize(work.shas.size());
        work.fetched.assign(work.shas.size(), 0);

        std::vector<std::thread> threads;
        for (int t = 0; t < GITHUB_WORKERS; ++t)
            threads.push_back(std::thread(fetchCommitFilesWorker, std::ref(work)));
        for (std::thread& thread: threads)
            thread.join();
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

    // When each config file last changed comes from its history (cached).
    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;
    // find code scopes against cached commits first
    std::vector<CodeScope> found = findCodeScopes(repoSnap->getConfigFiles(), commits);
    logLine("code evolution of " + repoName + ": config file histories in " + elapsed(stepStart));
    stepStart = std::chrono::steady_clock::now();

    // Leave out the files applying to a folder with no sources. This needs
    // the whole tree: if it can't be fetched, or was cut off, keep everything instead.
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
    // file there. Commits that changed none of the folder's docs, lockfiles or config files
    // must have changed source files, so they count without fetching their files. The others
    // have their files fetched (or read from the cache) and count if one is a source file.

    // This is cached data again
    std::map<std::string, FolderAnswers> folderAnswers = loadFolderAnswers(store, repoName, metadata.commitSha);
    bool answersChanged = false;
    CommitFiles filesBySha;
    int detailRequests = 0;
    bool failed = false;     // GitHub stopped answering: keep what we have, don't ask again
    bool retryLater = false; // something was left for the next request (see the save below)

    // Go through the existing history and fetch what we have
    std::vector<FolderWork> folderSavedInfo;
    for (const auto& [folder, indices] : scopesByFolder)
    {
        FolderWork thisFolder;
        thisFolder.indices = indices;
        thisFolder.folder = folder;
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
        thisFolder.since = saved.since;
        thisFolder.commits = folderCommits;
        if (saved.touchedOthers)
        {
            thisFolder.touchedOthers = *saved.touchedOthers;
            thisFolder.othersKnown = true;
        }
        thisFolder.folderCommitsTime = folderCommitsTime;

        folderSavedInfo.push_back(thisFolder);
    }

    for (auto& folder : folderSavedInfo)
    {
        // Sorts the commits made since the config change. Those whose files were fetched before
        // (for another folder, or by an earlier request) get them into filesBySha; the others go
        // into undecided, to be decided below.
        const std::chrono::steady_clock::time_point cacheStart = std::chrono::steady_clock::now();
        int fromCache = 0;   // for the log
        const FileCommits& commits = folder.commits;
        for (const GitHubCommit& commit : commits.commits)
        {
            if (commit.date <= folder.since || filesBySha.count(commit.sha) > 0)
                continue;
            if (auto cached = loadCachedCommitFiles(repoName, commit.sha, store))
            {
                filesBySha[commit.sha] = filenames(*cached);
                ++fromCache;
                continue;
            }
            folder.undecided.push_back(commit);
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
        if (folder.undecided.empty())
            touchingTime = "not needed";
        else if (folder.othersKnown)
        {
            touchedOthers = folder.touchedOthers;
            othersKnown = true;
            touchingTime = "saved";
        }
        else if (haveTree)
        {
            const std::vector<std::string> others = nonSourceFiles(folder.folder, repoFiles);
            othersCount = others.size();
            const std::chrono::steady_clock::time_point touchingStart = std::chrono::steady_clock::now();
            if (others.empty())
                othersKnown = true;
            else if (others.size() <= MAX_NON_SOURCE_PATHS)
            {
                auto [othersResponse, shas, notFullyAnswered] = getCommitsTouching(repoName, metadata.commitSha,
                                                                                   others, folder.since);
                othersKnown = othersResponse.ok();
                touchedOthers = shas;
                notFullyAnsweredCount = notFullyAnswered.size();
                // A file changed more often than one GraphQL answer holds: its commits are
                // listed page by page instead.
                for (const std::string& path : notFullyAnswered)
                {
                    if (!othersKnown)
                        break;
                    auto [pathResponse, pathCommits] = getFolderCommitsSince(repoName, metadata.commitSha, path, folder.since);
                    othersKnown = pathResponse.ok() && pathCommits.isComplete();
                    for (const GitHubCommit& commit : pathCommits.commits)
                        touchedOthers.insert(commit.sha);
                }
                if (!othersKnown)
                    logLine("fetching every commit's files for '" + folder.folder.string() + "' of " + repoName +
                            ": could not tell which commits changed its docs");
                touchingTime = elapsed(touchingStart);
            }
            // A full answer is final for this commit.
            if (othersKnown)
            {
                folder.touchedOthers = touchedOthers;
                folderAnswers[folder.folder.string()].touchedOthers = touchedOthers;
                answersChanged = true;
            }
        }
        folder.othersKnown = othersKnown;
        folder.cacheTime = cacheTime;
        folder.fromCache = fromCache;
        folder.touchingTime = touchingTime;
        folder.othersCount = othersCount;
        folder.notFullyAnsweredCount = notFullyAnsweredCount;
    }

    // Complete commit fetching
    // The undecided commits: a code change if they didn't touch the non-source files,
    // otherwise their files are fetched.
    std::vector<std::string> toFetch;
    std::set<std::string> inToFetch; // same shas, to find dupes

    for (FolderWork& folder : folderSavedInfo)
    {     
        for (const GitHubCommit& commit : folder.undecided)
        {
            if (failed)
                break;
            // Changed only source files here: a code change, no need for its files.
            if (folder.othersKnown && folder.touchedOthers.count(commit.sha) == 0)
            {
                folder.codeWithoutFiles.insert(commit.sha);
                continue;
            }
            if (inToFetch.count(commit.sha) > 0)
                continue;

            if (static_cast<int>(toFetch.size()) >= MAX_COMMIT_DETAILS)
            {
                retryLater = true;   // countCodeChanges marks the files incomplete
                ++folder.skippedAtLimit;
                continue;
            }
            toFetch.push_back(commit.sha);
            inToFetch.insert(commit.sha);
        }

        if (folder.commits.status == FetchStatus::Interrupted)
            retryLater = true;   // a page failed: the next request may get it
    }

    //const std::chrono::steady_clock::time_point fetchStart = std::chrono::steady_clock::now();
    if (!failed && !toFetch.empty())
    {
        CommitFilesWork work;
        work.pRepoName = &repoName;
        work.pStore = &store;
        work.shas = toFetch;   // from the collect step
        fetchCommitFilesInParallel(work);
        for (size_t i = 0; i < work.shas.size(); ++i)
        {
            if (work.fetched[i])
            {
                filesBySha[work.shas[i]] = std::move(work.files[i]);
                ++detailRequests;
            }
        }
        if (work.failed)
        {
            logLine("stopped fetching commit files of " + repoName + ": " + work.error);
            failed = true;
        }
    }
    logLine("code evolution of " + repoName + ": " + std::to_string(scopesByFolder.size()) +
            " folders, " + std::to_string(detailRequests) + " commit file requests, total " + elapsed(started));

    for (FolderWork& folder : folderSavedInfo)
    {
        for (size_t i : folder.indices)
            countCodeChanges(scopes[i], folder.commits, filesBySha, folder.codeWithoutFiles);
        logLine("code evolution of '" + folder.folder.string() + "' in " + repoName + ": " +
                std::to_string(folder.indices.size()) + " config files, " + std::to_string(folder.codeWithoutFiles.size()) +
                " commits counted without their files");
        logLine("  timings of '" + folder.folder.string() + "': " +
                "folder commits " + folder.folderCommitsTime + " (" + std::to_string(folder.commits.commits.size()) +
                " commits, " + std::string(toString(folder.commits.status)) + "); " +
                "cache " + folder.cacheTime + " (" + std::to_string(folder.fromCache) + " commits); " +
                "touching query " + folder.touchingTime + " (" + std::to_string(folder.othersCount) + " paths, " +
                std::to_string(folder.notFullyAnsweredCount) + " not fully answered); " +
                std::to_string(folder.skippedAtLimit) + " left for later");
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
    // Otherwise the next request continues from GitHub's answers so far.
    else if (answersChanged)
        saveFolderAnswers(store, repoName, metadata.commitSha, folderAnswers);
    return jsonResponse(200, reply);
}
