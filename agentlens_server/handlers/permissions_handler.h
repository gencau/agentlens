#pragma once

#include "handler_common.h"

#include <functional>
#include <string>

// GET /api/permissions?repo=owner/repo[&sha=<commit>]
// What the configuration files allow, ask about or deny, for each agent (see
// agentlens_core/analytics/permissions.h).
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
ApiResponse handlePermissions(const std::string& repoName, const std::string& sha);

// GET /api/permission-history?repo=owner/repo&sha=<analyzed commit>[&base=<earlier commit>]
ApiResponse handlePermissionHistory(const std::string& repoName, const std::string& sha, const std::string& base,
                                    const std::function<bool()>& disconnected = {});
