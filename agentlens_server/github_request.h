#pragma once

#include <optional>
#include "nlohmann/json.hpp"

extern std::optional<nlohmann::json> getGitHubRepo(std::string_view repo_string);
extern std::optional<nlohmann::json> getGitHubTree(std::string_view repo_string, std::string_view default_branch);