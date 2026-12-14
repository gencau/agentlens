#pragma once

#include "../snapshot/repo_snapshot.h"
#include "../github/request.h"
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include <nlohmann/json.hpp>

struct AnalyzedRepo
{
    std::string m_repoName;
    std::string m_commitSha;
    ConfigFileCollection m_collection;
};

std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getRepoSnapshot(const std::string& repoName, const std::string& commitSha);