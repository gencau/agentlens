#pragma once

#include "../../agentlens_core/agent_configs/config_files.h"
#include <nlohmann/json_fwd.hpp>
#include <string>

// Classify a tree already fetched for this analysis.
ConfigFileCollection classifyTree(const std::string& repoName, const nlohmann::json& tree);
