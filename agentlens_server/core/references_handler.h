#pragma once

#include "handler_common.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <string>

// GET /api/references?repo=owner/repo[&sha=<commit>]
// The paths each config file mentions, checked against the tree (see analytics/references.h).
// sha: the commit the page analyzed (from /api/analyze); without it, the branch head.
ApiResponse handleReferences(const std::string& repoName, const std::string& sha);

// Markdown configuration files: the ones whose text names paths for a reader.
// Symlinks and files over 256 KiB are skipped.
bool hasReferences(const ConfigFile& file);
