#include <fstream>
#include <iostream>

#include "parser.h"

using nlohmann::json;

json getJson(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
        throw std::runtime_error("Cannot open " + filename);

    return json::parse(file);
}

std::vector<GitHubTreeFile> parseFilesFromJson(const json& jsonFile)
{
    std::vector<GitHubTreeFile> paths;
    for (const auto &element: jsonFile.at("tree"))
    {
        if (element.at("type") == "blob")
        {
            std::optional<int> size = element.at("size").get<int>();
            if (*size == 0)
                size = std::nullopt;

            GitHubTreeFile file = {element.at("path").get<std::string>(), size};
            paths.push_back(file);
        }
    } 
    return paths;
}