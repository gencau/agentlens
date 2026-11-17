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

    std::cout << "Found " << configs.getConfigs().size() << " agent config files in directory: " << directory << std::endl;
    return 0;
}