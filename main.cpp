#include <iostream>
#include <optional>
#include "agent_configs/config_files.h"
#include "agent_configs/config_types.h"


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

    // Add a non-agent config file for testing
    configs.addConfig({std::filesystem::path(directory) / "README.md", ConfigType::Context});

    for (const auto& config : configs.getConfigs()) {
        std::optional<ConfigType> type = classifyConfig(config.getPath());
        if (type.has_value()) {
            std::cout << "Config File: " << config.getPath() << " - Type: " << toString(*type) << '\n';
        }
        else 
        {
            std::cout << "Config File: " << config.getPath() << " - Type: Unknown\n";
        }
    }

    std::cout << "Found " << configs.getConfigs().size() << " agent config files in directory: " << directory << std::endl;
    return 0;
}