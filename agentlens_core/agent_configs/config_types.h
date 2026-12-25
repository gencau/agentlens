#pragma once

#include <string_view>
#include <optional>
#include <filesystem>
#include <vector>
#include <map>
    
// Configuration types. Settings can also contain hooks. Plugin is any file inside a
// plugin or extension, whatever it is.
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

// The agents that read a configuration file, as bit flags: each agent is one bit, so
// one value can hold several, e.g. Agent::Claude | Agent::Copilot. 0 means none.
using Agents = unsigned int;
namespace Agent
{
    constexpr Agents Claude  = 1u << 0;
    constexpr Agents Codex   = 1u << 1;
    constexpr Agents Gemini  = 1u << 2;
    constexpr Agents Copilot = 1u << 3;
    constexpr Agents Cursor  = 1u << 4;
}

// The names of the agents in agents, e.g. {"Claude", "Copilot"}, always in the order above.
std::vector<std::string_view> agentNames(Agents agents);
// One agent's bit from its name, e.g. "Codex" gives Agent::Codex; nullopt if unknown.
std::optional<Agents> agentFromString(std::string_view name);

// Version of the classification rules. Snapshots saved with another version are
// classified again the next time the repository is analyzed.
constexpr int CLASSIFICATION_VERSION = 2;

// What a configuration file is, who it is written for and who reads it.
struct ClassifiedConfig
{
    ConfigType type;
    // The agents whose format this is, e.g. Claude for .claude/commands. 0 for a shared
    // format that is no single agent's, like AGENTS.md, .agents/skills or .mcp.json.
    Agents writtenFor;
    // Every agent that loads it, including writtenFor: Copilot CLI also reads .claude/commands.
    Agents readBy;
};

// Classify a single configuration file
std::optional<ConfigType> classifyConfig(const std::filesystem::path& path);

// Classify configuration files given a list of paths
std::map<std::filesystem::path, ClassifiedConfig> 
    classifyConfigs(const std::vector<std::filesystem::path>& paths);

