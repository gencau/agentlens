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
            std::optional<std::uintmax_t> size = std::nullopt;
            std::string path;
            GitHubTreeFile file;
            try
            {
                size = element.at("size").get<int>();
                path = element.at("path").get<std::string>();

                file = {path, size};
                paths.push_back(file);
            }
            catch(const std::exception& e)
            {
                // skip this one
                std::cerr << "Got invalid file in tree, skipping" << "\n";
                continue;
            } 
        }
    } 
    return paths;
}