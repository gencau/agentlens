#include "analyze.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/agent_configs/config_files.h"
#include "../../agentlens_core/json/parser.h"

using nlohmann::json;

// The most symlink targets fetched per analysis (one request each).
static constexpr int MAX_SYMLINK_TARGETS = 50;

// The saved tree of a commit: <sha>/tree.json. Raise the version when what is saved changes.
static const std::filesystem::path TREE_FILENAME = "tree.json";
static constexpr int TREE_VERSION = 1;

// The file entries of a tree listing, with only the fields parseFilesFromJson reads.
static json fileEntries(const json& listing)
{
    json files = json::array();
    if (!listing.is_object() || !listing.contains("tree") || !listing["tree"].is_array())
        return files;

    for (const json& entry : listing["tree"])
    {
        if (!entry.is_object() || entry.value("type", "") != "blob")
            continue;
        json file;
        for (const char* key : {"path", "type", "size", "mode", "sha"})
        {
            if (entry.contains(key))
                file[key] = entry[key];
        }
        files.push_back(file);
    }
    return files;
}

std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store)
{
    std::optional<json> saved = store.loadJson(repoName, commitSha, TREE_FILENAME);
    if (saved && saved->value("version", 0) == TREE_VERSION &&
        saved->contains("tree") && (*saved)["tree"].is_array())
    {
        GitHubResponse response;
        const bool complete = saved->value("complete", false);
        response.body = std::move(*saved);
        return {response, complete};
    }

    auto [response, complete] = getGitHubTree(repoName, commitSha);
    if (!response.ok())
        return {response, complete};

    json tree;
    tree["version"] = TREE_VERSION;
    tree["complete"] = complete;
    tree["tree"] = fileEntries(response.body);
    if (std::error_code ec = store.saveJson(repoName, commitSha, TREE_FILENAME, tree))
        logLine("could not save the tree of " + repoName + "@" + commitSha + ": " + ec.message());
    response.body = std::move(tree);
    return {response, complete};
}

std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getAnalyzedRepo(const std::string& repoName,
                                                                        const std::string& commitSha,
                                                                        JsonSnapshotStore& store)
{
    auto [treeResponse, complete] = getRepoTree(repoName, commitSha, store);
    if (!treeResponse.ok())
    {
        // Error response, no JSON files returned
        return {treeResponse, std::nullopt};
    }

    const std::vector<GitHubTreeFile> files = parseFilesFromJson(treeResponse.body);
    std::vector<std::filesystem::path> paths;
    for (const auto &file : files)
        paths.push_back(file.path);
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs(paths);

    ConfigFileCollection collection;
    int targetsFetched = 0;
    for (const auto &file : files)
    {
        const auto config = configs.find(file.path);
        if (config == configs.end())
            continue;

        if (!file.optSize)
        {
            logLine("skipping " + file.path.string() + " in " + repoName + ": no size in tree");
            continue;
        }

        const ClassifiedConfig& classified = config->second;
        ConfigFile cfgFile(file.path, classified.type, *file.optSize, file.isSymlink,
                           classified.writtenFor, classified.readBy, file.blobSha);

        // A symlink's target is the content of its blob. If it can't be fetched, the
        // target stays unknown ("").
        if (file.isSymlink && !file.blobSha.empty() && targetsFetched < MAX_SYMLINK_TARGETS)
        {
            ++targetsFetched;
            auto [targetResponse, target] = getSymlinkTarget(repoName, file.blobSha);
            if (targetResponse.ok())
                cfgFile.setSymlinkTarget(target);
            else
                logLine("no symlink target for " + file.path.string() + " in " + repoName + ": " + targetResponse.error);
        }
        collection.addConfig(cfgFile);
    }
    return {treeResponse, AnalyzedRepo{collection, complete}};
}