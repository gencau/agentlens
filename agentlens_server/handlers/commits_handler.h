#pragma once

#include "handler_common.h"
#include "../github/commit.h"
#include "../github/request.h"

#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

class JsonSnapshotStore;

// GET /api/getcommits?repo=owner/repo[&sha=<commit>]
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
ApiResponse handleGetCommits(const std::string& repoName, const std::string& sha);

// The files that differ between two commits of the same branch, whichever is newer.
// nullopt if the commits are on diverging lines or there are too many changes to list.
std::tuple<GitHubResponse, std::optional<std::set<std::string>>> changedBetween(const std::string& repoName,
                                                                              const std::string& a,
                                                                              const std::string& b);

// The config files' histories for this snapshot: the cached ones, with any file never
// fetched or interrupted fetched now (and the cache updated). Fills commits; returns
// an error reply only when there is nothing at all to show.
std::optional<ApiResponse> updateCommits(const std::string& repoName, const GitHubMetadata& metadata,
                                         const RepoSnapshot& repoSnap, CommitCollection& commits);

// True if some config file's history still has to be fetched again.
bool hasInterrupted(const CommitCollection& commits);

// The files a commit changed, if they were fetched before; nullopt otherwise.
std::optional<std::vector<FileChange>> loadCachedCommitFiles(const std::string& repoName, const std::string& sha,
                                                             JsonSnapshotStore& store);

// The files a commit changed: from the cache, or from GitHub (then cached).
// Cached as {"files": [{"filename", "status", "previous_filename"}]}.
// requests counts the requests sent to GitHub: a cached commit costs none.
std::tuple<GitHubResponse, std::vector<FileChange>> getCommitFilesCached(const std::string& repoName,
                                                                        const std::string& sha,
                                                                        JsonSnapshotStore& store,
                                                                        int& requests, bool* cacheFailed = nullptr);
