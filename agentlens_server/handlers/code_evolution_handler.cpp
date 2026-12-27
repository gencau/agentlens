#include "code_evolution_handler.h"
#include "../core/repo_tree.h"
#include "commits_handler.h"

#include "../analytics/code_evolution.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/parsers/json_parser.h"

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

    // A rule whose globs match more source files than this has its folder's commits' files
    // fetched instead of asking GitHub which commits touched those files.
    constexpr size_t MAX_GLOB_PATHS = 300;

    // How many commits' files one code evolution request may fetch from GitHub. Each is one
    // request; commits seen before come from the cache.
    constexpr int MAX_COMMIT_DETAILS = 200;
    const std::filesystem::path CODE_EVOLUTION_FILENAME = "code.json";
    // Version of code.json; raise it when the results change.
    constexpr int CODE_EVOLUTION_VERSION = 6;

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
        // A rule's globs (see globKey) -> the commits that changed a source file they match.
        std::map<std::string, std::set<std::string>> touchedMatching;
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
        bool hasFolderScope = false;            // one of its scopes has no globs
        std::map<std::string, std::set<std::string>> touchedMatching;   // the known ones, by globKey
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
        std::string globsTime = "not needed";
        int globQueries = 0;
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

    // One key for a rule's globs: {"src/**/*.ts", "test/**"} -> "src/**/*.ts\ntest/**".
    std::string globKey(const std::vector<std::string>& globs)
    {
        std::string key;
        for (const std::string& glob : globs)
            key += (key.empty() ? "" : "\n") + glob;
        return key;
    }

    // The commits after since that changed any of paths, added to touched. False if GitHub
    // didn't answer, or its answer may miss some. notFullyAnswered counts the paths changed
    // more often than one GraphQL answer holds: their commits are listed page by page instead.
    bool findCommitsTouching(const std::string& repoName, const std::string& sha,
                             const std::vector<std::string>& paths, const std::string& since,
                             std::set<std::string>& touched, size_t& notFullyAnsweredCount)
    {
        auto [response, shas, notFullyAnswered] = getCommitsTouching(repoName, sha, paths, since);
        if (!response.ok())
            return false;
        touched.insert(shas.begin(), shas.end());
        notFullyAnsweredCount += notFullyAnswered.size();
        for (const std::string& path : notFullyAnswered)
        {
            auto [pathResponse, pathCommits] = getFolderCommitsSince(repoName, sha, path, since);
            if (!pathResponse.ok() || !pathCommits.isComplete())
                return false;
            for (const GitHubCommit& commit : pathCommits.commits)
                touched.insert(commit.sha);
        }
        return true;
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
    // {"version": 5, "folders": {"<folder>": {"since", "commits", "touched_others": [sha, ...],
    //                                         "touched_matching": {"<globKey>": [sha, ...]}}}}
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
            if (entry.contains("touched_matching") && entry.at("touched_matching").is_object())
            {
                const json& matching = entry.at("touched_matching");
                for (auto glob = matching.begin(); glob != matching.end(); ++glob)
                {
                    if (!glob.value().is_array())
                        continue;
                    std::set<std::string>& shas = folderAnswers.touchedMatching[glob.key()];
                    for (const json& touched : glob.value())
                    {
                        if (touched.is_string())
                            shas.insert(touched.get<std::string>());
                    }
                }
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
            if (!folderAnswers.touchedMatching.empty())
                entry["touched_matching"] = folderAnswers.touchedMatching;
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

    // Sets the globs of the rules' scopes, from their frontmatter. False if a rule's text
    // couldn't be read: that rule keeps its whole folder and is marked incomplete.
    bool readRuleGlobs(std::vector<CodeScope>& scopes, const ConfigFileCollection& configs,
                       const std::map<std::string, std::string>& blobShas,
                       const std::string& repoName, JsonSnapshotStore& store)
    {
        std::map<std::string, size_t> scopeIndex;   // config path -> its index in scopes
        for (size_t i = 0; i < scopes.size(); ++i)
            scopeIndex[scopes[i].config.string()] = i;

        bool allRead = true;
        bool failed = false;   // GitHub stopped answering: later texts aren't asked for
        for (const ConfigFile& config : configs.getConfigs())
        {
            const std::string path = config.getPath().string();
            auto found = scopeIndex.find(path);
            if (config.getType() != ConfigType::Rule || found == scopeIndex.end())
                continue;

            // Snapshots saved before blob shas were kept get theirs from the tree.
            std::string blobSha = config.getBlobSha();
            auto inTree = blobShas.find(path);
            if (blobSha.empty() && inTree != blobShas.end())
                blobSha = inTree->second;

            CodeScope& scope = scopes[found->second];
            const std::optional<std::string> text = readConfigText(repoName, path, blobSha, store, failed);
            if (text)
                scope.globs = ruleGlobs(*text, config.getPath());
            else
            {
                scope.complete = false;
                allRead = false;
            }
        }
        return allRead;
    }

    // True if one of the folder's scopes can't tell whether commit is a code change without
    // its files. A file without globs can if the commit changed only source files in the
    // folder (codeForFolder); a rule with globs if GitHub said which commits touched the
    // files they match.
    bool needsFiles(const GitHubCommit& commit, const FolderWork& folder, const std::vector<CodeScope>& scopes,
                    bool codeForFolder)
    {
        for (size_t i : folder.indices)
        {
            const CodeScope& scope = scopes[i];
            if (commit.date <= scope.lastConfigChange)
                continue;   // not after this file's change: not counted for it
            if (scope.globs.empty())
            {
                if (!codeForFolder)
                    return true;
            }
            else if (folder.touchedMatching.count(globKey(scope.globs)) == 0)
                return true;
        }
        return false;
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

    bool failed = false;     // GitHub stopped answering: keep what we have, don't ask again
    bool retryLater = false; // something was left for the next request (see the save below)

    // The whole tree, to leave out the files applying to no source file and to know which
    // files a rule's globs match. If it can't be fetched, or was cut off, keep everything instead.
    std::vector<std::string> repoFiles;
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
    const bool haveTree = treeResponse.ok() && treeComplete;
    if (treeResponse.ok())
    {
        for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
        {
            blobShas[file.path.string()] = file.blobSha;
            if (haveTree)
                repoFiles.push_back(file.path.string());
        }
        logLine("code evolution of " + repoName + ": tree of " + std::to_string(blobShas.size()) +
                " files in " + elapsed(stepStart));
        stepStart = std::chrono::steady_clock::now();
    }

    // A rule's globs narrow its scope to the files they match.
    if (!readRuleGlobs(found, repoSnap->getConfigFiles(), blobShas, repoName, store))
        retryLater = true;   // a rule couldn't be read: the next request tries again

    // Leave out the files applying to no source file: a folder with none, or a rule whose
    // globs match none.
    std::vector<CodeScope> scopes;
    json noSource = json::array();
    std::map<std::string, std::vector<std::string>> matchingFiles;   // globKey -> the source files matched
    if (haveTree)
    {
        std::map<std::filesystem::path, bool> folderHasSource;   // checked once per folder
        for (const CodeScope& scope : found)
        {
            bool hasSource = false;
            if (scope.globs.empty())
            {
                if (folderHasSource.count(scope.folder) == 0)
                    folderHasSource[scope.folder] = hasSourceFiles(scope.folder, repoFiles);
                hasSource = folderHasSource[scope.folder];
            }
            else
            {
                const std::string key = globKey(scope.globs);
                if (matchingFiles.count(key) == 0)
                    matchingFiles[key] = sourceFilesOf(scope, repoFiles);
                hasSource = !matchingFiles[key].empty();
            }

            if (hasSource)
                scopes.push_back(scope);
            else
                noSource.push_back(scope.config.string());
        }
        logLine("code evolution of " + repoName + ": source check of " + std::to_string(folderHasSource.size()) +
                " folders and " + std::to_string(matchingFiles.size()) + " globs in " + elapsed(stepStart));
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

    // Go through the existing history and fetch what we have
    std::vector<FolderWork> folderSavedInfo;
    for (const auto& [folder, indices] : scopesByFolder)
    {
        FolderWork thisFolder;
        thisFolder.indices = indices;
        thisFolder.folder = folder;
        for (size_t i : indices)
        {
            if (scopes[i].globs.empty())
                thisFolder.hasFolderScope = true;
        }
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
        thisFolder.touchedMatching = saved.touchedMatching;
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
        // some commit is undecided and a file applies to the whole folder. Unknown without the
        // whole tree, for a folder with too many such files, or if GitHub's answer may miss
        // some commits.
        std::set<std::string> touchedOthers;
        bool othersKnown = false;
        size_t othersCount = 0;            // for the log
        size_t notFullyAnsweredCount = 0;
        std::string touchingTime = "-";
        if (folder.undecided.empty() || !folder.hasFolderScope)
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
                othersKnown = findCommitsTouching(repoName, metadata.commitSha, others, folder.since,
                                                  touchedOthers, notFullyAnsweredCount);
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

        // For each rule's globs: the commits that changed a source file they match. Only
        // needed if some commit is undecided. Unknown without the whole tree, for globs
        // matching too many files, or if GitHub's answer may miss some commits.
        if (!folder.undecided.empty() && haveTree)
        {
            const std::chrono::steady_clock::time_point globsStart = std::chrono::steady_clock::now();
            for (size_t i : folder.indices)
            {
                if (scopes[i].globs.empty())
                    continue;
                const std::string key = globKey(scopes[i].globs);
                if (folder.touchedMatching.count(key) > 0)
                    continue;   // saved, or asked for another rule with the same globs
                const std::vector<std::string>& paths = matchingFiles[key];
                if (paths.size() > MAX_GLOB_PATHS)
                    continue;

                std::set<std::string> touched;
                size_t notFullyAnswered = 0;
                ++folder.globQueries;
                if (!findCommitsTouching(repoName, metadata.commitSha, paths, folder.since, touched, notFullyAnswered))
                {
                    logLine("fetching every commit's files for " + scopes[i].config.string() + " of " + repoName +
                            ": could not tell which commits changed the files its globs match");
                    continue;
                }
                // A full answer is final for this commit.
                folder.touchedMatching[key] = touched;
                folderAnswers[folder.folder.string()].touchedMatching[key] = touched;
                answersChanged = true;
            }
            folder.globsTime = elapsed(globsStart);
        }
        folder.cacheTime = cacheTime;
        folder.fromCache = fromCache;
        folder.touchingTime = touchingTime;
        folder.othersCount = othersCount;
        folder.notFullyAnsweredCount = notFullyAnsweredCount;
    }

    // The undecided commits: for the files without globs, a code change if they didn't touch
    // the non-source files. Their files are fetched if a scope can't tell otherwise (see needsFiles).
    std::vector<std::string> toFetch;
    std::set<std::string> inToFetch; // same shas, to find dupes

    for (FolderWork& folder : folderSavedInfo)
    {     
        for (const GitHubCommit& commit : folder.undecided)
        {
            if (failed)
                break;
            // Changed only source files here: a code change for the files without globs.
            const bool codeForFolder = folder.othersKnown && folder.touchedOthers.count(commit.sha) == 0;
            if (codeForFolder)
                folder.codeWithoutFiles.insert(commit.sha);
            if (!needsFiles(commit, folder, scopes, codeForFolder))
                continue;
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
        {
            CodeScope& scope = scopes[i];
            if (scope.globs.empty())
            {
                countCodeChanges(scope, folder.commits, filesBySha, folder.codeWithoutFiles);
                continue;
            }
            // A rule with globs: the commits GitHub said touched the files they match, if it did.
            auto touched = folder.touchedMatching.find(globKey(scope.globs));
            if (touched != folder.touchedMatching.end())
                countCodeChanges(scope, folder.commits, filesBySha, touched->second, true);
            else
                countCodeChanges(scope, folder.commits, filesBySha);
        }
        logLine("code evolution of '" + folder.folder.string() + "' in " + repoName + ": " +
                std::to_string(folder.indices.size()) + " config files, " + std::to_string(folder.codeWithoutFiles.size()) +
                " commits counted without their files");
        logLine("  timings of '" + folder.folder.string() + "': " +
                "folder commits " + folder.folderCommitsTime + " (" + std::to_string(folder.commits.commits.size()) +
                " commits, " + std::string(toString(folder.commits.status)) + "); " +
                "cache " + folder.cacheTime + " (" + std::to_string(folder.fromCache) + " commits); " +
                "touching query " + folder.touchingTime + " (" + std::to_string(folder.othersCount) + " paths, " +
                std::to_string(folder.notFullyAnsweredCount) + " not fully answered); " +
                "globs " + folder.globsTime + " (" + std::to_string(folder.globQueries) + " queries); " +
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

    // The config files of types not compared with the code (commands, skills, settings...).
    json notCompared = json::array();
    for (const ConfigFile& config : repoSnap->getConfigFiles().getConfigs())
    {
        if (config.isSymlink() || isComparedWithCode(config.getType()))
            continue;
        notCompared.push_back({{"path", config.getPath().string()},
                               {"type", std::string(toString(config.getType()))},
                               {"link", fileLink(repoName, metadata.commitSha, config.getPath())}});
    }
    reply["not_compared"] = notCompared;
    bool complete = true;
    for (const CodeScope& scope : scopes)
        complete = complete && scope.complete;
    reply["complete"] = complete;

    // Cache the final counts only after listing the whole tree and finishing the history work.
    if (repoSnap->getFetchComplete() && haveTree && !retryLater && !failed && !hasInterrupted(commits))
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, CODE_EVOLUTION_FILENAME, reply))
            logLine("could not save code evolution of " + repoName + ": " + ec.message());
    }
    // Otherwise the next request continues from GitHub's answers so far.
    else if (answersChanged)
        saveFolderAnswers(store, repoName, metadata.commitSha, folderAnswers);
    return jsonResponse(200, reply);
}
