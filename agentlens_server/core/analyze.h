#pragma once

#include "../snapshot/repo_snapshot.h"
#include "../github/request.h"
#include <optional>
#include <string>
#include <tuple>
#include <vector>
#include <nlohmann/json.hpp>

// The config files found in a repo's tree.
struct AnalyzedRepo
{
    ConfigFileCollection m_collection;
    bool m_complete = false;   // false if GitHub truncated the tree
};

class JsonSnapshotStore;

std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getAnalyzedRepo(const std::string& repoName,
                                                                        const std::string& commitSha,
                                                                        JsonSnapshotStore& store);

// Classify a tree already fetched for this analysis.
ConfigFileCollection classifyTree(const std::string& repoName, const nlohmann::json& tree);
