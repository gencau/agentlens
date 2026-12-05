#pragma once

#include <nlohmann/json.hpp>
#include <string>

struct GitHubCommit
{
    std::string sha;
    std::string date;
};

extern void getGitHubCommits(const nlohmann::json& j, std::vector<GitHubCommit>& commits);
extern void to_json(nlohmann::json& j, const GitHubCommit& commit);