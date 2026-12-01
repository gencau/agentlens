#include <algorithm>
#include <iostream>

#include "config_types.h"

constexpr std::array<std::string_view, 3> agentConfigFiles = {
    "AGENTS.md",
    "CLAUDE.md",
    "GEMINI.md"
};

constexpr std::array<std::string_view, 6> skillConfigFilePaths = {
    ".claude",
    ".agents",
    ".gemini",
    ".cursor",
    ".github",
    ".codex"
};

// TODO: Handle settings, hooks, commands, MCP, subagents

static bool isSkillsFile(const std::filesystem::path& path)
{
    std::filesystem::path prev;
    for (const auto& part : path.parent_path()) 
    {      
        // iterates components: "/", "Users", ".claude", "skills", ...
        if (part == "skills" &&
            std::find(skillConfigFilePaths.begin(), skillConfigFilePaths.end(), prev.string()) != skillConfigFilePaths.end())
            return true;
        prev = part;
    }
    return false;
}

std::optional<ConfigType> classifyConfig(
    const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    if (std::any_of(agentConfigFiles.begin(), agentConfigFiles.end(), 
                    [&](const std::string_view& name){
                        return name == filename;
                    })) 
    {
        return ConfigType::Context;
    }
    else if (filename == "SKILL.md" && isSkillsFile(path))
    {
        return ConfigType::Skill;
    }
    return std::nullopt; // Unknown config type
}