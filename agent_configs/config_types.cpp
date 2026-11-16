#include "config_types.h"


std::optional<ConfigType> classifyConfig(
    const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    if (filename == "AGENTS.md" || filename == "CLAUDE.md" || filename == "GEMINI.md") 
    {
        return ConfigType::Context;
    }
    return std::nullopt; // Unknown config type
}