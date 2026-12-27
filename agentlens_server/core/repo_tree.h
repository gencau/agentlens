#pragma once

#include "../github/request.h"
#include <string>
#include <tuple>

class JsonSnapshotStore;

// The repo's files at a commit, as {"tree": [...]} with one entry per file, and whether the
// list is complete. Read from <sha>/tree.json if it was saved, otherwise fetched and saved.
std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store);
