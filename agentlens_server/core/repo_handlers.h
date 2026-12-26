#pragma once

#include "handler_common.h"

#include <string>

// GET /api/health
ApiResponse handleHealth();

// GET /api/repos?owner=...
ApiResponse handleRepos(const std::string &owner);

// GET /api/analyze?repo=owner/repo
ApiResponse handleAnalyze(const std::string &repoName);
