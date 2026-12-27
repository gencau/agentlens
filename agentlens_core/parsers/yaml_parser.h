#pragma once

#include <optional>
#include <string>
#include <nlohmann/json.hpp>

// A YAML document as JSON: maps become objects, sequences arrays, and plain scalars null,
// booleans, numbers or strings (see yamlScalar). Quoted and block scalars ("|", ">") stay
// strings. nullopt if the text isn't valid YAML or expands to too many values.
// "tools: [Read, Grep]\nmodel: sonnet" -> {"tools": ["Read", "Grep"], "model": "sonnet"}
std::optional<nlohmann::json> parseYaml(const std::string& text);

// An unquoted YAML value as YAML 1.2's core schema reads it.
// "" or "~" or "null" -> null, "true" -> true, "42" -> 42, "0x1F" -> 31, "1.5" -> 1.5,
// "yes" -> "yes", ".inf" -> ".inf" (JSON has no infinity). A value longer than 64
// characters is always a string.
nlohmann::json yamlScalar(const std::string& text);
