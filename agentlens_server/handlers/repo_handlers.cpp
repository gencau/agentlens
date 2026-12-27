#include "repo_handlers.h"
#include "../core/analyze.h"
#include "../core/repo_tree.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/analytics/structure.h"

#include <map>
#include <vector>

using nlohmann::json;

namespace
{
    // {"Context": {...}, "Skill": {...}} from a per-type stats map.
    template <typename Stats>
    json byTypeJson(const std::map<ConfigType, Stats> &statsByType)
    {
        json j = json::object();
        for (const auto &[type, stats] : statsByType)
            j[toString(type)] = stats;
        return j;
    }

    // Overall and per-type analytics for the "analytics" part of the reply.
    json analyticsJson(const ConfigFileCollection &collection)
    {
        const Structural structure(collection);
        return {
            {"size", structure.getSizeStats()},
            {"location", structure.getLocationStats()},
            {"size_by_type", byTypeJson(structure.getSizeByType())},
            {"location_by_type", byTypeJson(structure.getLocationByType())},
        };
    }

    // Saves the config files as the snapshot of this commit. Failures are logged, not returned.
    void saveConfigSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                            ConfigFileCollection collection, bool fetchComplete)
    {
        auto snap = newSnapshot(repoName, metadata, fetchComplete);
        if (!snap)
            return;
        snap->setConfigFileCollection(std::move(collection));

        // TODO: deal with directory that already exists
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveConfigs(*snap))
            logLine("could not save config snapshot of " + repoName + ": " + ec.message());
    }

    json analyzeReply(const std::string &repoName, const GitHubMetadata &metadata, bool complete,
                      std::vector<json> files, json analytics)
    {
        json reply;
        reply["repository"] = repoName;
        reply["branch"] = metadata.defaultBranch;
        reply["sha"] = metadata.commitSha;   // the page sends it back to ask about this commit
        reply["complete"] = complete;
        reply["count"] = files.size();
        reply["files"] = std::move(files);
        reply["analytics"] = std::move(analytics);
        return reply;
    }
} // namespace

ApiResponse handleHealth()
{
    return jsonResponse(200, json{{"status", 200}});
}

ApiResponse handleRepos(const std::string &owner)
{
    auto [response, repos] = getReposForOwner(owner);
    if (!response.ok() || !repos)
        return errorResponse(response.responseStatus, response.error);

    json reply;
    reply["owner"] = owner;
    reply["complete"] = repos->m_complete;
    reply["repos"] = repos->m_repos;
    return jsonResponse(200, reply);
}

ApiResponse handleAnalyze(const std::string &repoName, const std::string &sha, bool preview,
                          const std::function<bool()>& disconnected)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (sha.empty())
    {
        GitHubRepo repo;
        if (auto error = fetchBranchHead(repoName, repo))
            return *error;
        metadata = repo.m_metadata;
        repoSnap = store.load(repoName, metadata.commitSha);
    }
    else
    {
        if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
            return *error;
        preview = false;
    }

    // Classified by older rules: the tree is fetched and classified again below.
    if (repoSnap && !store.isClassifiedByCurrentRules(repoName, metadata.commitSha))
    {
        logLine("snapshot of " + repoName + "@" + metadata.commitSha + " was classified by older rules");
        repoSnap.reset();
    }
    // Resume an incomplete listing using any directory trees already saved.
    if (repoSnap && !repoSnap->getFetchComplete() && !preview)
    {
        logLine("snapshot of " + repoName + "@" + metadata.commitSha + " was made from a truncated tree");
        repoSnap.reset();
    }
    logLine("snapshot cache " + std::string(repoSnap ? "hit" : "miss") + " for " + repoName + "@" + metadata.commitSha);

    ConfigFileCollection collection;
    bool complete = false;

    if (repoSnap.has_value())
    {
        // Snapshot exists, use it (this copies the collection).
        collection = repoSnap->getConfigFiles();
        complete = repoSnap->getFetchComplete();
    }
    else
    {
        TreeProgress progress;
        progress.disconnected = disconnected;
        const TreeMode mode = preview ? TreeMode::Preview : TreeMode::Resume;
        auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store, mode, &progress);
        if (!treeResponse.ok())
            return errorResponse(treeResponse.responseStatus, treeResponse.error);

        if (!sha.empty() && !treeComplete)
        {
            if (!progress.more)
                return errorResponse(502, progress.error.empty() ? "Could not finish listing the repository" : progress.error);
            return jsonResponse(200, {{"repository", repoName}, {"sha", sha}, {"complete", false},
                                      {"directories", progress.directories}});
        }
        collection = classifyTree(repoName, treeResponse.body);
        complete = treeComplete;
        saveConfigSnapshot(repoName, metadata, collection, complete);   // takes a copy
    }

    json::array_t configs_json;
    for (const auto &config : collection.getConfigs())
    {
        json configf;
        to_json(configf, config);
        configf["link"] = fileLink(repoName, metadata.commitSha, config.getPath());
        configs_json.push_back(std::move(configf));
    }
    json analytics = analyticsJson(collection);

    return jsonResponse(200, analyzeReply(repoName, metadata, complete,
                                          std::move(configs_json), std::move(analytics)));
}
