#pragma once

#include "../github/request.h"
#include <functional>
#include <string>
#include <tuple>

class JsonSnapshotStore;

enum class TreeMode { Normal, Preview, Resume };

struct TreeProgress
{
    std::function<bool()> disconnected;
    int directories = 0;
    bool more = false;
    std::string error;
};

// Preview stops after the initial listing. Resume continues an incomplete saved listing.
std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store, TreeMode mode = TreeMode::Normal,
                                             TreeProgress* progress = nullptr);
