#include "analyze.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/agent_configs/config_files.h"
#include "../../agentlens_core/json/parser.h"

using nlohmann::json;


std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getRepoSnapshot(const std::string& repoName, const std::string& commitSha)
{
    auto [treeResponse, treeMetadata] = getGitHubTree(repoName, commitSha);
    if (treeResponse.responseStatus != 200)
    {
        // Error response, no JSON files returned
        return {treeResponse, std::nullopt};
    }

    ConfigFileCollection collection;
    for (const auto &file : parseFilesFromJson(treeResponse.body))
    {
        auto type = classifyConfig(file.path);
        if (!type)
            continue;

        if (!file.optSize)
        {
            logLine("skipping " + file.path.string() + " in " + repoName + ": no size in tree");
            continue;
        }

        ConfigFile cfgFile(file.path, *type, *file.optSize);
        collection.addConfig(cfgFile);
    }
    return {treeResponse, AnalyzedRepo{repoName, commitSha, collection}};
}