#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string>

struct GitHubCommit
{
    std::string filename;
    std::string sha;
    std::string date;

    static std::optional<GitHubCommit> from_json(const nlohmann::json& j);
};

extern void getGitHubCommits(const nlohmann::json& j, const std::string& path, std::vector<GitHubCommit>& commits);
extern void to_json(nlohmann::json& j, const GitHubCommit& commit);