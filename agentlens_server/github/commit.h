#pragma once

#include <nlohmann/json.hpp>
#include <string>

struct GitHubCommit
{
    std::string sha;
    std::string date;
};

extern void getGitHubCommits(nlohmann::json j, std::vector<GitHubCommit>& commits, std::string filename);
extern void to_json(nlohmann::json j, const GitHubCommit& commit);