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

std::vector<std::filesystem::path> parseFilesFromJson(json jsonFile)
{
    std::vector<std::filesystem::path> paths;
    for (auto &element: jsonFile.at("tree"))
    {
        if (element.at("type") == "blob")
            paths.emplace_back(element.at("path").get<std::string>());
    } 
    return paths;
}