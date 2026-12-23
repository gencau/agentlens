#include "analyze.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/agent_configs/config_files.h"
#include "../../agentlens_core/json/parser.h"

using nlohmann::json;


std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getAnalyzedRepo(const std::string& repoName, const std::string& commitSha)
{
    auto [treeResponse, complete] = getGitHubTree(repoName, commitSha);
    if (!treeResponse.ok())
    {
        // Error response, no JSON files returned
        return {treeResponse, std::nullopt};
    }

    const std::vector<GitHubTreeFile> files = parseFilesFromJson(treeResponse.body);
    std::vector<std::filesystem::path> paths;
    for (const auto &file : files)
        paths.push_back(file.path);
    const std::map<std::filesystem::path, ConfigType> configs = classifyConfigs(paths);

    ConfigFileCollection collection;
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

        ConfigFile cfgFile(file.path, config->second, *file.optSize);
        collection.addConfig(cfgFile);
    }
    return {treeResponse, AnalyzedRepo{collection, complete}};
}