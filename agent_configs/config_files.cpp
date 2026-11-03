#include "config_files.h"

#include <iostream>
#include <array>
#include <algorithm>
#include <string_view>

static constexpr std::array<std::string_view, 3> agentConfigFiles = {
    "AGENTS.md",
    "CLAUDE.md",
    "GEMINI.md"
};

bool isAgentConfig(const std::string_view filename) 
{
    return std::find(agentConfigFiles.begin(), agentConfigFiles.end(), filename) != agentConfigFiles.end(); 
}

ConfigFileCollection findConfigs(const std::filesystem::path& root)
{
    ConfigFileCollection configs;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) 
    {
        if (entry.is_regular_file() && isAgentConfig(entry.path().filename().string())) 
        {
            configs.addConfig({entry.path(), entry.path().filename().string()});
        }
    }
    return configs;
}

void ConfigFileCollection::print()
{
    for (const auto& config : configs) 
    {
        std::cout << "Config File: " << config.getPath() << '\n';
    }
    std::cout << std::endl;
}