#include "endpoints.h"
#include "analyze.h"

#include "../agentlens_core/agent_configs/config_files.h"
#include "../agentlens_core/analytics/structure.h"
#include "../agentlens_core/json/parser.h"
#include "../github/request.h"
#include "../github/commit.h"
#include "../snapshot/repo_snapshot.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../utils/time_utils.h"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <vector>
#include <chrono>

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

    // Fills repo with the repository's metadata and its default branch's head
    // commit (sha and committer date). Returns the error reply if a request
    // fails, nullopt on success.
    std::optional<ApiResponse> fetchBranchHead(const std::string &repoName, GitHubRepo &repo)
    {
        GitHubResponse response = getGitHubRepo(repoName, repo);
        if (!response.ok())
            return errorResponse(response.responseStatus, response.error);

        GitHubMetadata &metadata = repo.m_metadata;
        response = getBranchHead(repo.m_repoName, metadata.defaultBranch, metadata);
        if (!response.ok())
            return errorResponse(response.responseStatus, response.error);

        return std::nullopt;
    }

    // A snapshot of the branch head, fetched now. nullopt (and logged) if
    // GitHub's committer date can't be read.
    std::optional<RepoSnapshot> newSnapshot(const std::string &repoName, const GitHubMetadata &metadata, bool fetchComplete)
    {
        const auto committerDate = fromIsoUtc(metadata.committerDate);
        if (!committerDate)
        {
            logLine("not saving snapshot of " + repoName + ": unreadable committer date '" +
                    metadata.committerDate + "'");
            return std::nullopt;
        }
        return RepoSnapshot(repoName, metadata.commitSha, std::chrono::system_clock::now(), 
                            *committerDate, fetchComplete);
    }

    // The two save functions cache results on disk. Failures are logged rather
    // than returned: the GitHub requests succeeded, so the user still gets results.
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

    void saveCommitsSnapshot(const std::string &repoName, const GitHubMetadata &metadata,
                             CommitCollection commits)
    {

        auto snap = newSnapshot(repoName, metadata, /*fetchComplete=*/false);
        if (!snap)
            return;
        snap->setCommits(std::move(commits));

        // TODO: Check that directory exists here
        JsonSnapshotStore store;
        if (const std::error_code ec = store.saveCommits(*snap))
            logLine("could not save commits snapshot of " + repoName + ": " + ec.message());
    }

    json analyzeReply(const std::string &repoName, const std::string &branch, bool complete,
                      std::vector<json> files, json analytics)
    {
        json reply;
        reply["repository"] = repoName;
        reply["branch"] = branch;
        reply["complete"] = complete;
        reply["count"] = files.size();
        reply["files"] = std::move(files);
        reply["analytics"] = std::move(analytics);
        return reply;
    }

    // {"complete": true, "files": {"<path>": {"complete": ..., "commits": [...]}, ...}}
    json commitsReply(const CommitCollection &commits)
    {
        json reply;
        reply["complete"] = commits.isComplete();
        reply["files"] = commits;
        return reply;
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
    auto [response, repos] = getReposForOwner(owner);
    if (!response.ok() || !repos)
        return errorResponse(response.responseStatus, response.error);

    json reply;
    reply["owner"] = owner;
    reply["complete"] = repos->m_complete;
    reply["repos"] = repos->m_repos;
    return jsonResponse(200, reply);
}

ApiResponse handleAnalyze(const std::string &repoName)
{
    GitHubRepo gitHubRepo;
    if (auto error = fetchBranchHead(repoName, gitHubRepo))
        return *error;

    const GitHubMetadata &metadata = gitHubRepo.m_metadata;

    JsonSnapshotStore store;
    auto repoSnap = store.load(repoName, metadata.commitSha);
    logLine("snapshot cache " + std::string(repoSnap ? "hit" : "miss") + " for " + repoName + "@" + metadata.commitSha);

    ConfigFileCollection collection;
    bool complete = false;

    if (repoSnap.has_value())
    {
        // Snapshot exists, use it. getConfigFiles() is const, so this copies.
        collection = repoSnap->getConfigFiles();
        complete = repoSnap->getFetchComplete();
    }
    else
    {
        // No snapshot: fetch the tree from GitHub, then cache it.
        auto [treeResponse, analyzedRepo] = getAnalyzedRepo(repoName, metadata.commitSha);
        if (!treeResponse.ok() || !analyzedRepo)
            return errorResponse(treeResponse.responseStatus, treeResponse.error);

        collection = std::move(analyzedRepo->m_collection);
        complete = analyzedRepo->m_complete;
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

    return jsonResponse(200, analyzeReply(repoName, metadata.defaultBranch, complete,
                                          std::move(configs_json), std::move(analytics)));
}

ApiResponse handleGetCommits(const std::string& repoName)
{
    GitHubRepo gitHubRepo;
    if (auto error = fetchBranchHead(repoName, gitHubRepo))
        return *error;

    const GitHubMetadata &metadata = gitHubRepo.m_metadata;

    // load commits if available
    JsonSnapshotStore store;
    auto repoSnap = store.load(repoName, gitHubRepo.m_metadata.commitSha);
    if (repoSnap.has_value() && repoSnap->getCommits().has_value())
    {
        // commits fetched
        json reply = commitsReply(repoSnap->getCommits().value());
        return jsonResponse(200, reply);
    }
    else if (!repoSnap)
        // What to do if the repo snapshot wasn't even found? This shouldn't happen...
        return errorResponse(502, "Could not get repository snapshot when fetching commits for " +
                             repoName);

    const auto& configFiles = repoSnap->getConfigFiles().getConfigs();
    CommitCollection commits; // keep commit collection of each config file in repo

    for (const auto& file : configFiles)
    {
        // For each agent configuration file, get the list of commits between
        // today - 180 days and today.
        std::string path = file.getPath().string();
        auto [response, fileCommits] = getGitHubCommits(repoName, metadata.commitSha, path);
        if (response.ok())
        {
            // set commits for this file
            commits.setFileCommits(path, std::move(fileCommits));
        }
        else
        {
            return errorResponse(response.responseStatus, "Could not get commits for repository " +
                                 repoName + ": " + response.error);
        }
            
    }

    // Reply first: saving the snapshot takes the commits.
    json reply = commitsReply(commits);
    saveCommitsSnapshot(repoName, metadata, std::move(commits));

    return jsonResponse(200, reply);
}
