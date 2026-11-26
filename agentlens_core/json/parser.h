#pragma once

#include <vector>
#include <string>
#include <filesystem>
#include <nlohmann/json.hpp>

extern nlohmann::json getJson(const std::string& filename);
extern std::vector<std::filesystem::path> parseFilesFromJson(const nlohmann::json& jsonFile);
