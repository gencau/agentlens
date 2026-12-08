#pragma once

#include <optional>
#include <tuple>
#include <vector>
#include "nlohmann/json.hpp"

struct GitHubCommit;

struct GitHubResponse
{
    bool complete = false;
    int responseStatus = 200;
    std::string error = "";
    nlohmann::json body;
};

struct GitHubMetadata
{
    std::string defaultBranch = "";
    std::string commitSha = "";
    std::string committerDate = "";
};

struct GitHubRepo
{
    GitHubRepo() {}
    GitHubRepo(const std::string& repoName, const GitHubMetadata& metadata):
        m_repoName(repoName), m_metadata(metadata) {}
    std::string m_repoName = "";
    GitHubMetadata m_metadata;
};

extern GitHubResponse getGitHubRepo(std::string_view repo_string, GitHubRepo& repo);
extern std::tuple<GitHubResponse,GitHubMetadata> getGitHubTree(std::string_view repo_string, std::string_view default_branch);
extern std::tuple<std::vector<std::string>, GitHubResponse> getReposForOwner(const std::string& owner);
extern GitHubResponse getBranchHead(std::string_view repo_string, std::string_view defaultBranch, GitHubMetadata& metadata);
extern GitHubResponse getGitHubCommits(const std::string& repo_string, const std::string& sha,
                                       const std::string& path, std::vector<GitHubCommit>& commits);
