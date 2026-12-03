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
            GitHubTreeFile file = {element.at("path").get<std::string>(), element.value("size", std::uintmax_t{0})};
            paths.push_back(file);
        }
    } 
    return paths;
}