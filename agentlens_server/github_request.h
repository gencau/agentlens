#pragma once

#include <optional>
#include "nlohmann/json.hpp"

extern bool repoExists(std::string_view repo_string);
extern std::optional<nlohmann::json> getGitHubTree(std::string_view repo_string);