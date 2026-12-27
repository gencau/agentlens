#pragma once

#include <vector>
#include <string>
#include <filesystem>
#include <cstdint>
#include <optional>
#include <nlohmann/json.hpp>

struct GitHubTreeFile
{
    std::filesystem::path path;
    std::optional<std::uintmax_t> optSize = std::nullopt;
    // A symbolic link (git mode 120000). Its size is then the length of the path it points to.
    bool isSymlink = false;
    // Git's id for the file's content: two files with the same blob sha are identical.
    std::string blobSha;
};

extern nlohmann::json getJson(const std::string& filename);

// A JSON text as VS Code and the agents accept it: "//" and "/* */" comments and trailing
// commas are allowed. nullopt if it isn't valid.
// "{\"servers\": {}, // none yet\n}" -> {"servers": {}}
std::optional<nlohmann::json> parseJson(const std::string& text);
extern std::vector<GitHubTreeFile> parseFilesFromJson(const nlohmann::json& jsonFile);
