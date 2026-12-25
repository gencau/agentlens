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

// The repo's files at a commit, as {"tree": [...]} with one entry per file, and whether the
// list is complete. Read from <sha>/tree.json if it was saved, otherwise fetched and saved.
std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store);

std::tuple<GitHubResponse, std::optional<AnalyzedRepo>> getAnalyzedRepo(const std::string& repoName,
                                                                        const std::string& commitSha,
                                                                        JsonSnapshotStore& store);