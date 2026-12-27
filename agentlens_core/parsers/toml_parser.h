#pragma once

#include <optional>
#include <string>
#include <nlohmann/json.hpp>

// A TOML document as JSON: tables become objects, arrays arrays, and values strings,
// integers, floats or booleans. Dates and times become ISO 8601 strings, and infinity and
// NaN the text "inf" or "nan" (JSON has neither). nullopt if the text isn't valid TOML.
// "[mcp_servers.docs]\ncommand = \"npx\"" -> {"mcp_servers": {"docs": {"command": "npx"}}}
std::optional<nlohmann::json> parseToml(const std::string& text);
