#pragma once

#include "handler_common.h"

#include <string>

// GET /api/topics?repo=owner/repo[&sha=<commit>]
// What the context files talk about, from their headings (see analytics/topics.h).
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
ApiResponse handleTopics(const std::string& repoName, const std::string& sha);
