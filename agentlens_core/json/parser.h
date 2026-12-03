#pragma once

#include <vector>
#include <string>
#include <filesystem>
#include <nlohmann/json.hpp>

struct GitHubTreeFile
{
    std::filesystem::path path;
    std::uintmax_t size = 0;
};

extern nlohmann::json getJson(const std::string& filename);
extern std::vector<GitHubTreeFile> parseFilesFromJson(const nlohmann::json& jsonFile);
