#pragma once

#include <string_view>
#include <optional>
#include <filesystem>
#include <vector>
#include <map>
    
// Configuration types. Settings can also contain hooks.
// All others are only one type, except Plugin: everything inside a Claude Code plugin
// or Gemini CLI extension, whatever it is, since it is packaged to be installed elsewhere.
enum class ConfigType {
    Context,
    Command,
    Subagent,
    Skill,
    Settings,
    Hook,
    Rule,
    MCP,
    Plugin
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
        case ConfigType::Plugin:   return "Plugin";
    }
    return "Unknown";
}

constexpr std::optional<ConfigType> configTypeFromString(std::string_view t)
{
    for (ConfigType type : {ConfigType::Context, ConfigType::Command, ConfigType::Subagent, ConfigType::Skill,
                            ConfigType::Settings, ConfigType::Hook, ConfigType::Rule, ConfigType::MCP, ConfigType::Plugin})
        if (toString(type) == t)
            return type;
    return std::nullopt;
}

// Classify a single configuration file
std::optional<ConfigType> classifyConfig(const std::filesystem::path& path);

// Classify configuration files given a list of paths
std::map<std::filesystem::path, ConfigType> 
    classifyConfigs(const std::vector<std::filesystem::path>& paths);

