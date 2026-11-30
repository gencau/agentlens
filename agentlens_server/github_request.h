#pragma once

#include <optional>
#include <tuple>
#include <vector>
#include "nlohmann/json.hpp"

struct GitHubMetadata
{
    std::string defaultBranch;
    bool complete;
    int responseStatus;
    std::string error;
    nlohmann::json body;
};

struct GitHubRepo
{
    GitHubRepo(const std::string& repoName, const GitHubMetadata& metadata):
        m_repoName(repoName), m_metadata(metadata) {}
    std::string m_repoName;
    GitHubMetadata m_metadata;
};

extern GitHubRepo getGitHubRepo(std::string_view repo_string);
extern std::tuple<std::optional<nlohmann::json>,GitHubMetadata> getGitHubTree(std::string_view repo_string, std::string_view default_branch);
extern std::tuple<std::vector<std::string>, GitHubMetadata> getReposForOwner(const std::string& owner);