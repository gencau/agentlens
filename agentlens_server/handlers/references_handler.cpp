#include "references_handler.h"
#include "../core/repo_tree.h"
#include "commits_handler.h"

#include "../analytics/references.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/parsers/json_parser.h"

#include <map>
#include <set>
#include <vector>

using nlohmann::json;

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
    constexpr int REFERENCES_VERSION = 3;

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

bool hasReferences(const ConfigFile& file)
{
    if (file.isSymlink() || file.getSize() > MAX_REFERENCE_FILE_SIZE)
        return false;
    const std::string extension = file.getPath().extension().string();
    return extension == ".md" || extension == ".mdc" || file.getFilename() == ".cursorrules";
}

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
    bool complete = treeComplete && repoSnap->getFetchComplete();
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
