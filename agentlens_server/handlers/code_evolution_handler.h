#pragma once

#include "handler_common.h"

#include <functional>
#include <string>

// GET /api/codeevolution?repo=owner/repo[&sha=<commit>]
// How much code changed in each config file's folder since the file last changed
// (see analytics/code_evolution.h).
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
ApiResponse handleCodeEvolution(const std::string& repoName, const std::string& sha,
                                const std::function<bool()>& disconnected = {});
