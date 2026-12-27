#pragma once

#include "handler_common.h"

#include <functional>
#include <string>

// GET /api/health
ApiResponse handleHealth();

// GET /api/repos?owner=...
ApiResponse handleRepos(const std::string &owner);

// GET /api/analyze?repo=owner/repo[&preview=1 | &sha=...]
ApiResponse handleAnalyze(const std::string &repoName, const std::string &sha = "", bool preview = false,
                          const std::function<bool()>& disconnected = {});
