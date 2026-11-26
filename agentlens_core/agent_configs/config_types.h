#pragma once

#include <string_view>
#include <optional>
#include <filesystem>
    
// Configuration types. Settings can also contain hooks.
// All others are only one type.
enum class ConfigType {
    Context,
    Command,
    Subagent,
    Skill,
    Settings,
    Hook,
    Rule,
    MCP
};

constexpr std::string_view toString(ConfigType t) {
    switch (t) {
        case ConfigType::Context:  return "Context";
        case ConfigType::Command:  return "Command";
        case ConfigType::Subagent: return "Subagent";
        case ConfigType::Skill:    return "Skill";
        case ConfigType::Settings: return "Settings";
        case ConfigType::Hook:     return "Hook";
        case ConfigType::Rule:     return "Rule";
        case ConfigType::MCP:      return "MCP";
    }
    return "Unknown";
}

std::optional<ConfigType> classifyConfig(
    const std::filesystem::path& path);
