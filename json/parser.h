#pragma once

#include <vector>
#include <string>
#include <filesystem>

extern std::vector<std::filesystem::path> parseFilesFromJson(const std::string& filename);
