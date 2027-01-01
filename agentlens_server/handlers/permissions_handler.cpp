#include "permissions_handler.h"
#include "../core/repo_tree.h"
#include "../core/analyze.h"
#include "../analytics/permission_history.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/analytics/permissions.h"
#include "../../agentlens_core/parsers/json_parser.h"

#include <map>
#include <vector>

using nlohmann::json;

namespace
{
    const std::filesystem::path PERMISSIONS_FILENAME = "permissions.json";
    // Version of permissions.json; raise it when the results change.
    constexpr int PERMISSIONS_VERSION = 8;
    // Larger files are not read: configuration files are small, and every file is parsed.
    constexpr std::uintmax_t MAX_PERMISSIONS_FILE_SIZE = 256 * 1024;

    // The agent a file is written for, "" for a shared format.
    std::string writtenForName(const ConfigFile& file)
    {
        const std::vector<std::string_view> names = agentNames(file.getWrittenFor());
        return names.empty() ? "" : std::string(names.front());
    }

    // The unread entries of a file, for the log: "line 9: x; line 10: y".
    std::string joined(const std::vector<std::string>& entries)
    {
        std::string text;
        for (const std::string& entry : entries)
            text += (text.empty() ? "" : "; ") + entry;
        return text;
    }
} // namespace

struct PermissionSnapshot
{
    RepoPermissions permissions;
    json files = json::array();
    int read = 0;
    bool complete = true;
    Agents configured = 0;
};

// Read one revision with the same file selection and size checks for both views.
static PermissionSnapshot readSnapshot(const std::string& repoName, const std::string& sha,
                                       const ConfigFileCollection& configs, JsonSnapshotStore& store)
{
    bool failed = false;   // GitHub stopped answering: keep what we have, don't ask again
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    bool treeFetched = false;
    int toRead = 0;
    int filesRead = 0;
    std::vector<FilePermissions> read;
    json files = json::array();
    Agents configured = 0;   // agents with a file in their own format, of any type
    for (const ConfigFile& config : configs.getConfigs())
    {
        configured |= config.getWrittenFor();
        if (!mayDeclarePermissions(config))
            continue;
        const std::string path = config.getPath().generic_string();
        json entry = {
            {"path", path},
            {"link", fileLink(repoName, sha, config.getPath())},
            {"type", std::string(toString(config.getType()))},
            {"written_for", writtenForName(config)}
        };

        if (config.getSize() > MAX_PERMISSIONS_FILE_SIZE)
        {
            logLine("permissions of " + repoName + ": " + path + ": not read, larger than " +
                    std::to_string(MAX_PERMISSIONS_FILE_SIZE / 1024) + " KiB");
            entry["read"] = false;
            entry["too_large"] = true;
            files.push_back(entry);
            continue;
        }
        ++toRead;

        // Snapshots saved before blob shas were kept get theirs from the tree, fetched once.
        std::string blobSha = config.getBlobSha();
        if (blobSha.empty() && !treeFetched)
        {
            treeFetched = true;
            auto [treeResponse, treeComplete] = getRepoTree(repoName, sha, store);
            if (treeResponse.ok())
            {
                for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
                    blobShas[file.path.string()] = file.blobSha;
            }
        }
        if (blobSha.empty())
            blobSha = blobShas[config.getPath().string()];

        const std::optional<std::string> text = readConfigText(repoName, config.getPath().string(), blobSha, store, failed);
        entry["read"] = text.has_value();
        entry["too_large"] = false;
        if (text)
        {
            ++filesRead;
            const FilePermissions permissions = readPermissions(config, *text);
            entry["ok"] = permissions.ok;
            entry["unread"] = permissions.unread;
            if (!permissions.ok)
                logLine("permissions of " + repoName + ": " + path + ": not valid in its format");
            if (!permissions.unread.empty())
                logLine("permissions of " + repoName + ": " + path + ": " + std::to_string(permissions.unread.size()) +
                        " unread: " + joined(permissions.unread));
            read.push_back(permissions);
        }
        files.push_back(entry);
    }

    return {combinePermissions(read, configured), std::move(files), filesRead, filesRead == toRead, configured};
}

ApiResponse handlePermissions(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    // Computed before for this sha, by the same rules.
    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, PERMISSIONS_FILENAME, PERMISSIONS_VERSION))
        return jsonResponse(200, *cached);

    PermissionSnapshot snapshot = readSnapshot(repoName, metadata.commitSha, repoSnap->getConfigFiles(), store);
    json reply = snapshot.permissions;
    reply["version"] = PERMISSIONS_VERSION;
    reply["files"] = std::move(snapshot.files);
    reply["files_read"] = snapshot.read;
    reply["complete"] = snapshot.complete;

    // Cache results only after listing the whole tree and reading every eligible file.
    if (snapshot.complete && repoSnap->getFetchComplete())
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, PERMISSIONS_FILENAME, reply))
            logLine("could not save permissions of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}

// Do not turn a missing or malformed permission file into an apparent change of access.
static json problems(const PermissionSnapshot& snapshot)
{
    json issues = json::array();
    for (const json& file : snapshot.files)
    {
        if (!file.value("ok", false) || !file.at("unread").empty())
            issues.push_back(file.at("path"));
    }
    return issues;
}

ApiResponse handlePermissionHistory(const std::string& repoName, const std::string& sha, const std::string& base,
                                    const std::function<bool()>& disconnected)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> head;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, head))
        return *error;
    if (!head->getFetchComplete())
        return jsonResponse(200, {{"waiting_for_head", true}, {"head", GitHubCommit{metadata.commitSha, metadata.committerDate}}});
    if (!head->hasCommits())
        return errorResponse(409, "Open Maintenance again to load the commit history.");

    const auto revisions = permissionRevisions(head->getConfigFiles(), *head->getCommits(), metadata.commitSha);
    json reply = {{"revisions", revisions}, {"head", GitHubCommit{metadata.commitSha, metadata.committerDate}}};
    if (revisions.empty() && base.empty())
        return jsonResponse(200, reply);

    // Only a commit in this snapshot's permission history can select a cached tree.
    const GitHubCommit* selected = nullptr;
    for (const GitHubCommit& revision : revisions)
    {
        if (base.empty() || revision.sha == base)
        {
            selected = &revision;
            break;
        }
    }
    if (!selected || selected->sha.size() != 40 ||
        selected->sha.find_first_not_of("0123456789abcdef") != std::string::npos)
        return errorResponse(400, "Choose a commit from this repository’s permission history.");
    reply["base"] = *selected;

    TreeProgress progress;
    progress.disconnected = disconnected;
    const TreeMode mode = base.empty() ? TreeMode::Preview : TreeMode::Resume;
    auto [response, complete] = getRepoTree(repoName, selected->sha, store, mode, &progress);
    if (!complete)
    {
        if (progress.more || (response.ok() && mode == TreeMode::Preview))
            reply["directories"] = progress.directories;
        else
        {
            const std::string error = response.ok() ? progress.error : response.error;
            reply["error"] = "Could not finish listing files at the earlier commit " +
                             selected->sha.substr(0, 7) + "." + (error.empty() ? "" : " " + error);
        }
        return jsonResponse(200, reply);
    }

    const auto previous = classifyTree(repoName, response.body);
    response.body = nullptr;
    auto before = readSnapshot(repoName, selected->sha, previous, store);
    auto after = readSnapshot(repoName, metadata.commitSha, head->getConfigFiles(), store);
    reply["before_issues"] = problems(before);
    reply["after_issues"] = problems(after);
    if (!reply["before_issues"].empty() || !reply["after_issues"].empty())
    {
        reply["error"] = "Some files could not be fully read. A comparison could mistake missing rules for changes.";
        return jsonResponse(200, reply);
    }
    // A configured agent can have no rules at one end of the comparison.
    before.permissions.agents |= before.configured;
    after.permissions.agents |= after.configured;
    reply["changes"] = permissionChanges(before.permissions, after.permissions);
    return jsonResponse(200, reply);
}
