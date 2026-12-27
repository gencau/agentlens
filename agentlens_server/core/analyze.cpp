#include "analyze.h"
#include "repo_tree.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/agent_configs/config_files.h"
#include "../../agentlens_core/parsers/json_parser.h"

using nlohmann::json;

// The most symlink targets fetched per analysis (one request each).
static constexpr int MAX_SYMLINK_TARGETS = 50;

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

    auto collection = classifyTree(repoName, treeResponse.body);
    return {std::move(treeResponse), AnalyzedRepo{std::move(collection), complete}};
}

ConfigFileCollection classifyTree(const std::string& repoName, const json& tree)
{
    const std::vector<GitHubTreeFile> files = parseFilesFromJson(tree);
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
    return collection;
}
