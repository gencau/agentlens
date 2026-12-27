#include "permissions_handler.h"
#include "../core/repo_tree.h"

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
    constexpr int PERMISSIONS_VERSION = 5;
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

    bool failed = false;   // GitHub stopped answering: keep what we have, don't ask again
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    bool treeFetched = false;
    int toRead = 0;
    int filesRead = 0;
    std::vector<FilePermissions> read;
    json files = json::array();
    Agents configured = 0;   // agents with a file in their own format, of any type
    for (const ConfigFile& config : repoSnap->getConfigFiles().getConfigs())
    {
        configured |= config.getWrittenFor();
        if (!mayDeclarePermissions(config))
            continue;
        const std::string path = config.getPath().generic_string();
        json entry = {
            {"path", path},
            {"link", fileLink(repoName, metadata.commitSha, config.getPath())},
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
            auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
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

    json reply = combinePermissions(read, configured);
    reply["version"] = PERMISSIONS_VERSION;
    reply["files"] = files;
    reply["files_read"] = filesRead;
    const bool complete = filesRead == toRead;
    reply["complete"] = complete;

    // Saved when every file was read: a later request reads the others.
    if (complete)
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, PERMISSIONS_FILENAME, reply))
            logLine("could not save permissions of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}
