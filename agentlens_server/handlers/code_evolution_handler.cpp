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
    // Pages per folder in one background batch.
    constexpr size_t FOLDER_PAGES_PER_BATCH = 5;
    const std::filesystem::path CODE_EVOLUTION_FILENAME = "code.json";
    // Version of code.json; raise it when the results change.
    constexpr int CODE_EVOLUTION_VERSION = 7;

    // Multi-threaded fetch settings
    constexpr int GITHUB_WORKERS = 3;

    // GitHub's answers about each folder, kept between code evolution requests at one commit.
    const std::filesystem::path CODE_FOLDERS_FILENAME = "code-folders.json";

    // What GitHub answered about one folder at one commit.
    struct FolderAnswers
    {
        std::string since;                                   // the answers are for commits after this date
        size_t pages = 0;                                    // successful pages, including bot-only pages
        FileCommits commits;                                 // complete or waiting for the next page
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
        std::string touchingTime = "not needed";
        int fromCache = 0;
        size_t othersCount = 0;
        size_t notFullyAnsweredCount = 0;
        std::string globsTime = "not needed";
        int globQueries = 0;
    };

    struct CommitFilesWork
    {
        // Inputs: only read when threads run
        const std::string* pRepoName = nullptr;
        JsonSnapshotStore* pStore = nullptr;
        std::vector<std::string> shas;
        std::function<bool()> disconnected;

        // Results, written by each thread in their assigned slots
        std::vector<std::vector<FileChange>> files; // the changes in shas[i]
        std::vector<char> fetched; // 1 once files[i] is set

        // Shared and written by each thread
        std::atomic<size_t> next{0}; // next commit to pick
        std::atomic<int> requests{0};
        std::atomic<bool> cacheFailed{false};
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

    // Add the commits touching these paths. Report a bounded path lookup separately from a failed request.
    static FetchStatus findCommitsTouching(const std::string& repoName, const std::string& sha,
                                           const std::vector<std::string>& paths, const std::string& since,
                                           std::set<std::string>& touched, size_t& notFullyAnsweredCount)
    {
        auto [response, shas, notFullyAnswered] = getCommitsTouching(repoName, sha, paths, since);
        if (!response.ok())
            return FetchStatus::Interrupted;
        touched.insert(shas.begin(), shas.end());
        notFullyAnsweredCount += notFullyAnswered.size();
        for (const std::string& path : notFullyAnswered)
        {
            auto [pathResponse, pathCommits] = getFolderCommitsSince(repoName, sha, path, since);
            if (!pathResponse.ok())
                return FetchStatus::Interrupted;
            if (!pathCommits.isComplete())
                return pathCommits.status;
            for (const GitHubCommit& commit : pathCommits.commits)
                touched.insert(commit.sha);
        }
        return FetchStatus::Complete;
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
    // {"version": 7, "scopes": {...}, "folders": {"<folder>": {"since", "pages", "commits", "touched_others": [sha, ...],
    //                                         "touched_matching": {"<globKey>": [sha, ...]}}}}
    std::map<std::string, FolderAnswers> loadFolderAnswers(JsonSnapshotStore& store, const std::string& repoName,
                                                           const std::string& sha, json* scopes = nullptr)
    {
        std::map<std::string, FolderAnswers> answers;
        std::optional<json> saved = loadCachedResult(store, repoName, sha, CODE_FOLDERS_FILENAME,
                                                     CODE_EVOLUTION_VERSION);
        if (!saved || !saved->contains("folders") || !(*saved)["folders"].is_object())
            return answers;

        if (scopes && saved->contains("scopes"))
            *scopes = std::move((*saved)["scopes"]);

        const json& folders = (*saved)["folders"];
        for (auto it = folders.begin(); it != folders.end(); ++it)   // it.key() is the folder
        {
            const json& entry = it.value();
            if (!entry.is_object())
                continue;

            FolderAnswers folderAnswers;
            folderAnswers.since = entry.value("since", "");
            if (!entry.contains("commits") || !entry.contains("pages") || !entry["pages"].is_number_unsigned())
                continue;
            auto commits = FileCommits::from_json(entry.at("commits"));
            if (!commits)
                continue;
            folderAnswers.commits = std::move(*commits);
            folderAnswers.pages = entry["pages"].get<size_t>();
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
            answers[it.key()] = std::move(folderAnswers);
        }
        return answers;
    }

    // Saves the folder answers for this commit, in the format loadFolderAnswers reads.
    bool saveFolderAnswers(JsonSnapshotStore& store, const std::string& repoName, const std::string& sha,
                           const std::map<std::string, FolderAnswers>& answers, const json& scopes)
    {
        json folders = json::object();
        for (const auto& [folder, folderAnswers] : answers)
        {
            if (folderAnswers.pages == 0)
                continue;
            json entry = {{"since", folderAnswers.since}, {"pages", folderAnswers.pages},
                          {"commits", folderAnswers.commits}};
            if (folderAnswers.touchedOthers)
                entry["touched_others"] = *folderAnswers.touchedOthers;
            if (!folderAnswers.touchedMatching.empty())
                entry["touched_matching"] = folderAnswers.touchedMatching;
            folders[folder] = entry;
        }
        json toSave = {{"version", CODE_EVOLUTION_VERSION}, {"folders", folders}};
        if (scopes.is_object())
            toSave["scopes"] = scopes;
        if (const std::error_code ec = store.saveJson(repoName, sha, CODE_FOLDERS_FILENAME, toSave))
        {
            logLine("could not save the folder answers of " + repoName + ": " + ec.message());
            return false;
        }
        return true;
    }

    void fetchCommitFilesWorker(CommitFilesWork& work)
    {
        BackgroundGitHubRequests background(work.disconnected);
        while (!work.failed)
        {
            // returns the old value and adds one (thread safe)
            const size_t i = work.next.fetch_add(1);
            if (i >= work.shas.size())
                break; // we're done here

            int requests = 0; // for this thread only
            bool cacheFailed = false;
            auto [response, changes] = getCommitFilesCached(*work.pRepoName, work.shas[i],
                                                             *work.pStore, requests, &cacheFailed);
            if (cacheFailed)
                work.cacheFailed = true;
            work.requests += requests;
            if (!response.ok())
            {
                work.failed = true;
                std::lock_guard<std::mutex> lock(work.errorMutex);
                if (work.error.empty())
                    work.error = response.error;
                break;
            }
            work.files[i] = std::move(changes);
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

    using FolderScopes = std::map<std::filesystem::path, std::vector<size_t>>;

    // Reuse answers for folders untouched by every commit since the earlier snapshot.
    static std::map<std::string, FolderAnswers> earlierFolderAnswers(
        JsonSnapshotStore& store, const std::string& repoName, const std::string& sha,
        const FolderScopes& folders, int& detailRequests, const std::function<bool()>& disconnected)
    {
        const std::string base = store.latestShaWithFile(repoName, sha, CODE_FOLDERS_FILENAME);
        if (base.empty())
            return {};

        auto answers = loadFolderAnswers(store, repoName, base);
        for (auto it = answers.begin(); it != answers.end();)
        {
            if (it->first.empty() || !folders.count(it->first) || !it->second.commits.isComplete())
                it = answers.erase(it);
            else
                ++it;
        }

        // Spend fewer requests checking the range than fetching each candidate folder.
        if (answers.size() < 3)
            return {};
        CommitFilesWork work;
        work.pRepoName = &repoName;
        work.pStore = &store;
        work.disconnected = disconnected;
        const size_t limit = std::min<size_t>(answers.size() - 2, MAX_COMMIT_DETAILS);
        work.shas = getRecentCommitRange(repoName, sha, base, limit);
        if (work.shas.empty())
            return {};
        fetchCommitFilesInParallel(work);
        detailRequests += work.requests;
        if (work.failed)
            return {};

        const auto changed = changedFolders(work.files);
        if (!changed)
            return {};
        for (const std::string& path : *changed)
            answers.erase(path);
        logLine("code evolution of " + repoName + ": " + std::to_string(answers.size()) +
                " unchanged folders after checking " + std::to_string(work.shas.size()) + " commits since " + base);
        return answers;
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

    // Restore the source check and rule globs for this exact set of config histories.
    static bool restoreScopes(const json& saved, const std::vector<CodeScope>& found,
                              std::vector<CodeScope>& scopes, json& noSource)
    {
        if (!saved.is_object() || saved.size() != found.size())
            return false;
        std::vector<CodeScope> restored;
        json omitted = json::array();
        for (CodeScope scope : found)
        {
            const std::string path = scope.config.string();
            if (!saved.contains(path))
                return false;
            const json& entry = saved[path];
            if (!entry.contains("since") || entry["since"] != scope.lastConfigChange ||
                !entry.contains("source") || !entry["source"].is_boolean() ||
                !entry.contains("globs") || !entry["globs"].is_array())
                return false;
            for (const auto& glob : entry["globs"])
            {
                if (!glob.is_string())
                    return false;
                scope.globs.push_back(glob.get<std::string>());
            }
            if (entry["source"] == true)
                restored.push_back(std::move(scope));
            else
                omitted.push_back(path);
        }
        scopes = std::move(restored);
        noSource = std::move(omitted);
        return true;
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
            if (commit.date <= scope.since())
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

    struct EvolutionRequest
    {
        const std::string& repoName;
        const std::string& sha;
        const std::string& snapshotDate;
        JsonSnapshotStore& store;
        const ConfigFileCollection& configs;
        const std::function<bool()>& disconnected;
    };

    struct ScopeSelection
    {
        std::vector<CodeScope> scopes;
        json noSource = json::array();
        std::vector<std::string> repoFiles;
        std::map<std::string, std::vector<std::string>> matchingFiles;
        bool haveTree = false;
        bool resumed = false;
        bool complete = false;
        size_t folderCount = 0;
    };

    struct FolderCache
    {
        std::map<std::string, FolderAnswers> folders;
        json scopes;
        bool changed = false;
        bool queriesComplete = true;
    };

    // Commit details and progress shared by all folders in this request.
    struct CommitBatch
    {
        CommitFiles filesBySha;
        int requests = 0;
        size_t remaining = 0;
        size_t fetched = 0;
        size_t historyPages = 0;
        bool moreHistory = false;
        bool canResume = false;
        bool failed = false;
        bool cacheFailed = false;
    };

    // Record which configurations apply to source files and keep the paths matched by each glob set.
    static size_t selectSourceScopes(const std::vector<CodeScope>& found, ScopeSelection& selection, json& answers)
    {
        std::map<std::filesystem::path, bool> folderHasSource;
        for (const CodeScope& scope : found)
        {
            bool hasSource;
            if (scope.globs.empty())
            {
                if (folderHasSource.count(scope.folder) == 0)
                    folderHasSource[scope.folder] = hasSourceFiles(scope.folder, selection.repoFiles);
                hasSource = folderHasSource[scope.folder];
            }
            else
            {
                const std::string key = globKey(scope.globs);
                if (selection.matchingFiles.count(key) == 0)
                    selection.matchingFiles[key] = sourceFilesOf(scope, selection.repoFiles);
                hasSource = !selection.matchingFiles.at(key).empty();
            }

            const std::string path = scope.config.string();
            answers[path] = {{"since", scope.lastConfigChange}, {"source", hasSource}, {"globs", scope.globs}};
            if (hasSource)
                selection.scopes.push_back(scope);
            else
                selection.noSource.push_back(path);
        }
        return folderHasSource.size();
    }

    // Restore the scope decisions or check the files in the current tree.
    static ScopeSelection prepareScopes(const EvolutionRequest& request, std::vector<CodeScope> found,
                                        json& answers, bool completeSnapshot)
    {
        ScopeSelection selection;
        if (completeSnapshot && restoreScopes(answers, found, selection.scopes, selection.noSource))
        {
            selection.resumed = true;
            selection.complete = true;
            logLine("code evolution of " + request.repoName + ": reused source checks and rule globs");
            return selection;
        }

        answers = json::object();
        const auto treeStart = std::chrono::steady_clock::now();
        std::map<std::string, std::string> blobShas;
        auto [response, complete] = getRepoTree(request.repoName, request.sha, request.store);
        selection.haveTree = response.ok() && complete;
        if (response.ok())
        {
            for (const GitHubTreeFile& file : parseFilesFromJson(response.body))
            {
                blobShas[file.path.string()] = file.blobSha;
                if (selection.haveTree)
                    selection.repoFiles.push_back(file.path.string());
            }
            logLine("code evolution of " + request.repoName + ": tree of " + std::to_string(blobShas.size()) +
                    " files in " + elapsed(treeStart));
        }
        else
            logLine("could not get the tree of " + request.repoName + " for code evolution: " + response.error);

        const auto sourceStart = std::chrono::steady_clock::now();
        const bool rulesRead = readRuleGlobs(found, request.configs, blobShas, request.repoName, request.store);
        selection.complete = completeSnapshot && selection.haveTree && rulesRead;
        if (selection.haveTree)
        {
            const size_t folders = selectSourceScopes(found, selection, answers);
            logLine("code evolution of " + request.repoName + ": source check of " + std::to_string(folders) +
                    " folders and " + std::to_string(selection.matchingFiles.size()) + " globs in " + elapsed(sourceStart));
        }
        else
            selection.scopes = std::move(found);
        return selection;
    }

    // Fetch the union of the files' counting windows.
    static FolderWork makeFolder(const std::filesystem::path& path, const std::vector<size_t>& indices,
                                 const std::vector<CodeScope>& scopes)
    {
        FolderWork folder;
        folder.folder = path;
        folder.indices = indices;
        folder.since = scopes[indices.front()].since();
        for (size_t i : indices)
        {
            folder.since = std::min(folder.since, scopes[i].since());
            if (scopes[i].globs.empty())
                folder.hasFolderScope = true;
        }
        return folder;
    }

    // Continue each unfinished folder at the first page that has not been saved.
    static void loadFolderHistory(const EvolutionRequest& request, FolderWork& folder, FolderCache& cache,
                                  CommitBatch& batch)
    {
        const std::string path = folder.folder.string();
        FolderAnswers& saved = cache.folders[path];
        if (saved.since != folder.since && (!saved.commits.isComplete() || saved.since > folder.since))
        {
            saved = FolderAnswers{};
            saved.since = folder.since;
        }

        const auto started = std::chrono::steady_clock::now();
        const size_t before = saved.pages;
        while (!batch.failed && !saved.commits.isComplete() && saved.pages - before < FOLDER_PAGES_PER_BATCH)
        {
            const auto response = getFolderCommitPage(request.repoName, request.sha, path, folder.since,
                                                      saved.pages + 1, saved.commits);
            if (!response.ok())
            {
                logLine("stopped fetching code changes of " + request.repoName + " at '" + path +
                        "': " + response.error);
                batch.failed = true;
                break;
            }
            ++saved.pages;
            cache.changed = true;
        }
        batch.historyPages += saved.pages;
        if (!saved.commits.isComplete())
            batch.moreHistory = true;
        folder.folderCommitsTime = before == saved.pages ? "saved" : elapsed(started);
        folder.commits.status = saved.commits.status;
        for (const GitHubCommit& commit : saved.commits.commits)
        {
            if (commit.date > folder.since && commit.date <= request.snapshotDate)
                folder.commits.commits.push_back(commit);
        }
        folder.touchedMatching = saved.touchedMatching;
        if (saved.touchedOthers)
        {
            folder.touchedOthers = *saved.touchedOthers;
            folder.othersKnown = true;
            folder.touchingTime = "saved";
        }
    }

    static std::vector<FolderWork> loadFolderHistories(const EvolutionRequest& request, ScopeSelection& selection,
                                                       FolderCache& cache, CommitBatch& batch)
    {
        FolderScopes groups;
        for (size_t i = 0; i < selection.scopes.size(); ++i)
            groups[selection.scopes[i].folder].push_back(i);

        selection.folderCount = groups.size();
        if (cache.folders.empty() && selection.haveTree && groups.size() >= 3)
        {
            cache.folders = earlierFolderAnswers(request.store, request.repoName, request.sha, groups,
                                                 batch.requests, request.disconnected);
            cache.changed = !cache.folders.empty();
        }

        std::vector<FolderWork> folders;
        for (const auto& [path, indices] : groups)
        {
            FolderWork folder = makeFolder(path, indices, selection.scopes);
            loadFolderHistory(request, folder, cache, batch);
            folders.push_back(std::move(folder));
        }
        return folders;
    }

    // Split commits in the folder window into cache hits and undecided commits.
    static void readCachedFiles(const EvolutionRequest& request, FolderWork& folder, CommitFiles& filesBySha)
    {
        const auto started = std::chrono::steady_clock::now();
        for (const GitHubCommit& commit : folder.commits.commits)
        {
            if (filesBySha.count(commit.sha) > 0)
                continue;
            if (auto cached = loadCachedCommitFiles(request.repoName, commit.sha, request.store))
            {
                filesBySha[commit.sha] = filenames(*cached);
                ++folder.fromCache;
            }
            else
                folder.undecided.push_back(commit);
        }
        folder.cacheTime = elapsed(started);
    }

    // Identify commits that touched non-source files in the folder.
    static void checkNonSourceFiles(const EvolutionRequest& request, const ScopeSelection& selection,
                                    FolderWork& folder, FolderCache& cache)
    {
        if (!folder.hasFolderScope || folder.othersKnown)
            return;

        const auto others = nonSourceFiles(folder.folder, selection.repoFiles);
        folder.othersCount = others.size();
        if (others.size() > MAX_NON_SOURCE_PATHS)
            return;
        if (!others.empty())
        {
            const auto started = std::chrono::steady_clock::now();
            const auto status = findCommitsTouching(request.repoName, request.sha, others, folder.since,
                                                    folder.touchedOthers, folder.notFullyAnsweredCount);
            folder.touchingTime = elapsed(started);
            if (status != FetchStatus::Complete)
            {
                if (status == FetchStatus::Interrupted)
                    cache.queriesComplete = false;
                logLine("fetching every commit's files for '" + folder.folder.string() + "' of " + request.repoName +
                        ": could not tell which commits changed its docs");
                return;
            }
        }
        folder.othersKnown = true;
        cache.folders.at(folder.folder.string()).touchedOthers = folder.touchedOthers;
        cache.changed = true;
    }

    // Query each distinct set of rule globs once per folder.
    static void checkRuleGlobs(const EvolutionRequest& request, const ScopeSelection& selection,
                               FolderWork& folder, FolderCache& cache)
    {
        const auto started = std::chrono::steady_clock::now();
        for (size_t i : folder.indices)
        {
            const CodeScope& scope = selection.scopes[i];
            if (scope.globs.empty())
                continue;
            const std::string key = globKey(scope.globs);
            if (folder.touchedMatching.count(key) > 0)
                continue;
            const auto& paths = selection.matchingFiles.at(key);
            if (paths.size() > MAX_GLOB_PATHS)
                continue;

            std::set<std::string> touched;
            size_t notFullyAnswered = 0;
            ++folder.globQueries;
            const auto status = findCommitsTouching(request.repoName, request.sha, paths, folder.since,
                                                    touched, notFullyAnswered);
            if (status != FetchStatus::Complete)
            {
                if (status == FetchStatus::Interrupted)
                    cache.queriesComplete = false;
                logLine("fetching every commit's files for " + scope.config.string() + " of " + request.repoName +
                        ": could not tell which commits changed the files its globs match");
                continue;
            }
            cache.folders.at(folder.folder.string()).touchedMatching[key] = touched;
            folder.touchedMatching[key] = std::move(touched);
            cache.changed = true;
        }
        folder.globsTime = elapsed(started);
    }

    // Save completed folder queries before fetching the next batch of commit details.
    static void prepareCommitBatch(const EvolutionRequest& request, const ScopeSelection& selection,
                                   std::vector<FolderWork>& folders, FolderCache& cache, CommitBatch& batch)
    {
        for (FolderWork& folder : folders)
        {
            readCachedFiles(request, folder, batch.filesBySha);
            if (batch.failed || !selection.haveTree || (folder.undecided.empty() && folder.commits.isComplete()))
                continue;
            checkNonSourceFiles(request, selection, folder, cache);
            checkRuleGlobs(request, selection, folder, cache);
        }

        const bool saveScopes = selection.complete && selection.haveTree && !batch.failed && cache.queriesComplete;
        if (cache.changed || saveScopes)
            batch.cacheFailed = !saveFolderAnswers(request.store, request.repoName, request.sha, cache.folders,
                                                  (selection.resumed || saveScopes) ? cache.scopes : json());
        batch.canResume = selection.resumed || saveScopes;
    }

    // Count each needed SHA once, including those beyond the current request budget.
    static std::vector<std::string> collectCommitDetails(std::vector<FolderWork>& folders,
                                                         const std::vector<CodeScope>& scopes, CommitBatch& batch)
    {
        std::vector<std::string> toFetch;
        std::set<std::string> needed;
        for (FolderWork& folder : folders)
        {
            for (const GitHubCommit& commit : folder.undecided)
            {
                const bool codeForFolder = folder.othersKnown && folder.touchedOthers.count(commit.sha) == 0;
                if (codeForFolder)
                    folder.codeWithoutFiles.insert(commit.sha);
                if (!needsFiles(commit, folder, scopes, codeForFolder) || !needed.insert(commit.sha).second)
                    continue;

                if (batch.failed || batch.requests + static_cast<int>(toFetch.size()) >= MAX_COMMIT_DETAILS)
                    ++folder.skippedAtLimit;
                else
                    toFetch.push_back(commit.sha);
            }
        }
        batch.remaining = needed.size();
        return toFetch;
    }

    static void fetchCommitDetails(const EvolutionRequest& request, std::vector<std::string> toFetch,
                                   CommitBatch& batch)
    {
        if (toFetch.empty())
            return;

        CommitFilesWork work;
        work.pRepoName = &request.repoName;
        work.pStore = &request.store;
        work.disconnected = request.disconnected;
        work.shas = std::move(toFetch);
        fetchCommitFilesInParallel(work);
        batch.requests += work.requests;
        if (work.cacheFailed)
            batch.cacheFailed = true;
        for (size_t i = 0; i < work.shas.size(); ++i)
        {
            if (work.fetched[i])
            {
                batch.filesBySha[work.shas[i]] = filenames(work.files[i]);
                ++batch.fetched;
                --batch.remaining;
            }
        }
        if (work.failed)
        {
            logLine("stopped fetching commit files of " + request.repoName + ": " + work.error);
            batch.failed = true;
        }
    }

    static void logFolderTimings(const std::string& repoName, const FolderWork& folder)
    {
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

    static void countFolderChanges(const FolderWork& folder, std::vector<CodeScope>& scopes,
                                   const CommitFiles& filesBySha)
    {
        for (size_t i : folder.indices)
        {
            CodeScope& scope = scopes[i];
            if (scope.globs.empty())
            {
                countCodeChanges(scope, folder.commits, filesBySha, folder.codeWithoutFiles);
                continue;
            }
            const auto touched = folder.touchedMatching.find(globKey(scope.globs));
            if (touched != folder.touchedMatching.end())
                countCodeChanges(scope, folder.commits, filesBySha, touched->second, true);
            else
                countCodeChanges(scope, folder.commits, filesBySha);
        }
    }

    static json evolutionReply(const EvolutionRequest& request, const ScopeSelection& selection)
    {
        json files = json::array();
        bool complete = true;
        for (const CodeScope& scope : selection.scopes)
        {
            json entry = scope;
            entry["link"] = fileLink(request.repoName, request.sha, scope.config);
            files.push_back(std::move(entry));
            complete = complete && scope.complete;
        }

        json notCompared = json::array();
        for (const ConfigFile& config : request.configs.getConfigs())
        {
            if (config.isSymlink() || isComparedWithCode(config.getType()))
                continue;
            notCompared.push_back({{"path", config.getPath().string()},
                                   {"type", std::string(toString(config.getType()))},
                                   {"link", fileLink(request.repoName, request.sha, config.getPath())}});
        }
        json reply;
        reply["version"] = CODE_EVOLUTION_VERSION;
        reply["files"] = std::move(files);
        reply["no_source"] = selection.noSource;
        reply["not_compared"] = std::move(notCompared);
        reply["complete"] = complete;
        return reply;
    }

    // Progress and quota estimates apply only to this response.
    static json batchProgress(const std::string& sha, const CommitBatch& batch)
    {
        const auto now = std::time(nullptr);
        const auto pause = gitHubRateLimit().backgroundPause(now);
        const bool pending = batch.moreHistory || (batch.remaining > 0 && batch.fetched > 0);
        const bool more = pending && !batch.failed && !batch.cacheFailed && batch.canResume && pause.message.empty();
        json progress = {{"more", more}, {"remaining", batch.remaining}, {"sha", sha},
                         {"history_pages", batch.historyPages}, {"more_history", batch.moreHistory}};
        const int quota = gitHubRateLimit().remaining(now);
        if (quota >= 0)
            progress["rest_remaining"] = quota;
        if (!pause.message.empty())
        {
            progress["message"] = pause.message;
            if (pause.retryAt > now)
                progress["retry_at"] = pause.retryAt;
        }
        else if (batch.cacheFailed)
            progress["message"] = "Could not save progress to the local cache.";
        else if (!more)
            progress["message"] = "Some histories or file lists could not be checked.";
        return progress;
    }

    static ApiResponse finishEvolution(const EvolutionRequest& request, const ScopeSelection& selection,
                                       const CommitBatch& batch)
    {
        json reply = evolutionReply(request, selection);
        if (selection.complete && !batch.moreHistory && !batch.failed && batch.remaining == 0)
        {
            const auto ec = request.store.saveJson(request.repoName, request.sha, CODE_EVOLUTION_FILENAME, reply);
            if (ec)
                logLine("could not save code evolution of " + request.repoName + ": " + ec.message());
        }
        else
        {
            reply["complete"] = false;
            reply["progress"] = batchProgress(request.sha, batch);
        }
        return jsonResponse(200, reply);
    }
} // namespace

ApiResponse handleCodeEvolution(const std::string& repoName, const std::string& sha,
                                const std::function<bool()>& disconnected)
{
    BackgroundGitHubRequests background(disconnected);
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, CODE_EVOLUTION_FILENAME,
                                       CODE_EVOLUTION_VERSION))
        return jsonResponse(200, *cached);

    const auto started = std::chrono::steady_clock::now();
    CommitCollection commits;
    if (auto error = updateCommits(repoName, metadata, *repoSnap, commits))
        return *error;

    const EvolutionRequest request{repoName, metadata.commitSha, metadata.committerDate, store,
                                   repoSnap->getConfigFiles(), disconnected};
    auto found = findCodeScopes(request.configs, commits, repoSnap->getCommitterDate());
    logLine("code evolution of " + repoName + ": config file histories in " + elapsed(started));

    FolderCache cache;
    cache.folders = loadFolderAnswers(store, repoName, request.sha, &cache.scopes);
    const bool completeSnapshot = repoSnap->getFetchComplete() && !hasInterrupted(commits);
    ScopeSelection selection = prepareScopes(request, std::move(found), cache.scopes, completeSnapshot);

    CommitBatch batch;
    auto folders = loadFolderHistories(request, selection, cache, batch);
    prepareCommitBatch(request, selection, folders, cache, batch);
    auto toFetch = collectCommitDetails(folders, selection.scopes, batch);
    fetchCommitDetails(request, std::move(toFetch), batch);
    logLine("code evolution of " + repoName + ": " + std::to_string(selection.folderCount) +
            " folders, " + std::to_string(batch.requests) + " commit file requests, total " + elapsed(started));

    for (const FolderWork& folder : folders)
    {
        countFolderChanges(folder, selection.scopes, batch.filesBySha);
        logFolderTimings(repoName, folder);
    }
    return finishEvolution(request, selection, batch);
}
