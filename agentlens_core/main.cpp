#include <iostream>
#include <optional>
#include "agent_configs/config_files.h"
#include "agent_configs/config_types.h"

#include "parsers/json_parser.h"

using nlohmann::json;

int main(int argc, char* argv[]) {
    
    std::string directory{};
    if (argc > 1) {
        directory = argv[1];
    } 
    else 
    {
        std::cout << "Enter the directory path: ";
        std::getline(std::cin, directory);
    }

    ConfigFileCollection configs(findConfigs(directory));
    configs.print();

    std::cout << "Found " << configs.getConfigs().size() << " agent config files in directory: " << directory << std::endl;

    // TESTING
    std::string treePath("/Users/gen/workspace/agentlens/tests/live_data/claude.json");
    

    json jsonFile;
    std::vector<GitHubTreeFile> paths;
    
    try
    {
        jsonFile = getJson(treePath);
        paths = parseFilesFromJson(jsonFile);
    }
    catch(const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
    
    std::vector<std::filesystem::path> filePaths;
    for (const auto& path : paths)
        filePaths.push_back(path.path);

    const std::map<std::filesystem::path, ClassifiedConfig> types = classifyConfigs(filePaths);

    ConfigFileCollection jsonConfigs;
    for (const auto& path : paths)
    {
        const auto type = types.find(path.path);
        if (type != types.end() && path.optSize.has_value())
            jsonConfigs.addConfig({path.path, type->second.type, path.optSize.value(), path.isSymlink,
                                   type->second.writtenFor, type->second.readBy, path.blobSha});
    }
    std::cout << "JSON configurations: " << '\n';
    jsonConfigs.print(); 

    return 0;
}