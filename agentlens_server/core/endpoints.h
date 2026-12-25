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

// GET /api/getcommits?repo=owner/repo[&sha=<commit>]
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
extern ApiResponse handleGetCommits(const std::string& repoName, const std::string& sha);

// GET /api/codeevolution?repo=owner/repo[&sha=<commit>]
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
extern ApiResponse handleCodeEvolution(const std::string& repoName, const std::string& sha);

// GET /api/references?repo=owner/repo[&sha=<commit>]
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
extern ApiResponse handleReferences(const std::string& repoName, const std::string& sha);

// GET /api/topics?repo=owner/repo[&sha=<commit>]
// What the context files talk about, from their headings (see analytics/topics.h).
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
extern ApiResponse handleTopics(const std::string& repoName, const std::string& sha);
