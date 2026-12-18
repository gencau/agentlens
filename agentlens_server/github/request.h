#pragma once

#include <optional>
#include <tuple>
#include <vector>
#include "nlohmann/json.hpp"

struct GitHubCommit;

struct GitHubResponse
{
    int responseStatus = 200;
    std::string error = "";
    nlohmann::json body;

    bool ok() const { return responseStatus == 200; }

    static GitHubResponse failure(int status, const std::string& message)
    {
        GitHubResponse resp;
        resp.responseStatus = status;
        resp.error = message;
        return resp;
    }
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

struct GitHubRepos
{
    bool m_complete = false;
    std::vector<std::string> m_repos;
};

extern GitHubResponse getGitHubRepo(std::string_view repo_string, GitHubRepo& repo);
extern std::tuple<GitHubResponse, bool> getGitHubTree(std::string_view repo_string, std::string_view commitSha);
extern std::tuple<GitHubResponse, std::optional<GitHubRepos>> getReposForOwner(const std::string& owner);
extern GitHubResponse getBranchHead(std::string_view repo_string, std::string_view defaultBranch, GitHubMetadata& metadata);
extern std::tuple<GitHubResponse,bool> getGitHubCommits(const std::string& repo_string, const std::string& sha,
                                                        const std::string& path, std::vector<GitHubCommit>& commits);
