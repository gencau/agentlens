#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

#include "parser.h"

using nlohmann::json;

std::vector<std::filesystem::path> parseFilesFromJson(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
        throw std::runtime_error("Cannot open " + filename);

    json data = json::parse(file);
    
    std::vector<std::filesystem::path> paths;
    for (auto &element: data.at("tree"))
    {
        if (element.at("type") == "blob")
            paths.emplace_back(element.at("path").get<std::string>());
    } 
    return paths;
}