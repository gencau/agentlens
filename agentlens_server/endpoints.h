#pragma once

#include <string>

struct ApiResponse
{
    int status = 200;
    std::string body;
    std::string contentType = "application/json";
};

extern ApiResponse errorResponse(int status, const std::string &message);

// GET /api/health
extern ApiResponse handleHealth();

// GET /api/repos?owner=...
extern ApiResponse handleRepos(const std::string &owner);

// GET /api/analyze?repo=owner/repo
extern ApiResponse handleAnalyze(const std::string &repoName);

// GET /api/getcommits?repo=owner/repo
extern ApiResponse handleGetCommits(const std::string& repoName);
