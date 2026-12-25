#pragma once

#include "../github/commit.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <filesystem>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// When each configuration type first appeared on the branch: the oldest commit of any
// of its current files, at their current path.
struct TypeIntroduction
{
    ConfigType type = ConfigType::Context;
    std::filesystem::path path;   // the file that oldest commit changed
    std::string sha;
    std::string date;             // ISO 8601, the commit's committer date
    bool complete = true;         // false if a file's history was cut off or not fetched:
                                  // the type may have appeared before this date
};

// One entry per type with at least one commit, oldest first. Types introduced by the
// same commit keep the ConfigType order.
std::vector<TypeIntroduction> findTypeIntroductions(const ConfigFileCollection& configs,
                                                    const CommitCollection& commits);

void to_json(nlohmann::json& j, const TypeIntroduction& introduction);
