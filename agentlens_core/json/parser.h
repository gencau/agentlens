#pragma once

#include <vector>
#include <string>
#include <filesystem>
#include <cstdint>
#include <nlohmann/json.hpp>

struct GitHubTreeFile
{
    std::filesystem::path path;
    std::optional<std::uintmax_t> optSize = std::nullopt;
};

extern nlohmann::json getJson(const std::string& filename);
extern std::vector<GitHubTreeFile> parseFilesFromJson(const nlohmann::json& jsonFile);
