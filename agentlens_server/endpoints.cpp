#include "endpoints.h"

#include "../agentlens_core/agent_configs/config_files.h"
#include "../agentlens_core/analytics/structure.h"
#include "../agentlens_core/json/parser.h"
#include "github/request.h"
#include "github/commit.h"
#include "logging/logging.h"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <vector>

using nlohmann::json;

namespace
{
    ApiResponse jsonResponse(int status, const json &body)
    {
        return {status, body.dump(), "application/json"};
    }

    std::string fileLink(const std::string &repoName, const std::string &ref,
                         const std::filesystem::path &path)
    {
        return "https://github.com/" + repoName + "/blob/" + ref + "/" + path.string();
    }
} // namespace

// Use JSON for errors: messages can contain the repo name the
// user typed, which must not be rendered as markup by a browser.
ApiResponse errorResponse(int status, const std::string &message)
{
    return jsonResponse(status, json{{"error", message}});
}

ApiResponse handleHealth()
{
    return jsonResponse(200, json{{"status", 200}});
}

ApiResponse handleRepos(const std::string &owner)
{
    auto [repos, metadata] = getReposForOwner(owner);
    if (metadata.responseStatus != 200)
        return errorResponse(metadata.responseStatus, metadata.error);

    json reply;
    reply["owner"] = owner;
    reply["complete"] = metadata.complete;
    reply["repos"] = repos;
    return jsonResponse(200, reply);
}

ApiResponse handleAnalyze(const std::string &repoName)
{
    GitHubRepo gitHubRepo;
    GitHubResponse repoResponse = getGitHubRepo(repoName, gitHubRepo);
    if (repoResponse.responseStatus != 200)
        return errorResponse(repoResponse.responseStatus, repoResponse.error);

    GitHubMetadata metadata = gitHubRepo.m_metadata;
    const std::string defaultBranch = metadata.defaultBranch;
    getCommitSHA(gitHubRepo.m_repoName, defaultBranch, metadata);

    auto [treeResponse, treeMetadata] = getGitHubTree(gitHubRepo.m_repoName, metadata.commitSha);
    if (treeResponse.responseStatus != 200)
        return errorResponse(treeResponse.responseStatus, "Could not get tree for repository " +
                                                          repoName + ": " + treeResponse.error);

    // Permalinks to this exact commit when we have its SHA, otherwise to the branch.
    const std::string ref = treeMetadata.commitSha.empty() ? defaultBranch : treeMetadata.commitSha;

    std::vector<json> agentConfigs;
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
        json entry = cfgFile;
        entry["link"] = fileLink(repoName, ref, file.path);
        agentConfigs.push_back(std::move(entry));
        collection.addConfig(cfgFile);
    }
    /// Build analytics
    Structural str(collection);
    json sizeStats;
    json locationStats;
    to_json(sizeStats, str.getSizeStats());
    to_json(locationStats, str.getLocationStats());

    // By-type analytics
    json sizeStatsByType;
    json locationStatsByType;
    const std::map<ConfigType, SizeStats>& sizesByType = str.getSizeByType();
    const std::map<ConfigType, LocationStats>& locationByType = str.getLocationByType();
    for (const auto &[type, stats] : sizesByType)
    {
        json typeStats;
        to_json(typeStats, stats);
        sizeStatsByType[toString(type)] = typeStats;
    }
    for (const auto &[type, stats] : locationByType)
    {
        json typeStats;
        to_json(typeStats, stats);
        locationStatsByType[toString(type)] = typeStats;
    }

    json reply;
    reply["repository"] = repoName;
    reply["branch"] = defaultBranch;
    reply["complete"] = treeResponse.complete;
    reply["count"] = agentConfigs.size();
    reply["files"] = agentConfigs;

    // Add analytics, global and by configuration type
    reply["analytics"]["size"] = sizeStats;
    reply["analytics"]["location"] = locationStats;
    reply["analytics"]["size_by_type"] = sizeStatsByType;
    reply["analytics"]["location_by_type"] = locationStatsByType;
    return jsonResponse(200, reply);
}

ApiResponse handleGetCommits(const std::string& repoName)
{
    GitHubRepo gitHubRepo;
    GitHubResponse repoResponse = getGitHubRepo(repoName, gitHubRepo);
    if (repoResponse.responseStatus != 200)
        return errorResponse(repoResponse.responseStatus, repoResponse.error);

    GitHubMetadata metadata = gitHubRepo.m_metadata;
    const std::string defaultBranch = metadata.defaultBranch;
    getCommitSHA(gitHubRepo.m_repoName, defaultBranch, metadata);

    // For each agent configuration file, get the list of commits between
    // today - 180 days and today.
    std::vector<GitHubCommit> commits;
    GitHubResponse response = getGitHubCommits(repoName, metadata.commitSha, commits);
    if (response.responseStatus != 200)
        return errorResponse(response.responseStatus, "Could not get commits for repository " +
                                                      repoName + ": " + response.error);
    json jcommits;

    for (const auto &commit : commits)
    {
        jcommits[commit.sha] = commit.date;
    }

    json reply;
    reply["commits"] = jcommits;
    return jsonResponse(200, reply);
}
