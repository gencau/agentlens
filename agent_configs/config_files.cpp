#include "config_files.h"

#include <iostream>
#include <array>
#include <algorithm>
#include <string_view>

ConfigFileCollection findConfigs(const std::filesystem::path& root)
{
    ConfigFileCollection configs;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) 
    {
        if (entry.is_regular_file()) 
        {
            std::optional<ConfigType> type = classifyConfig(entry.path().filename().string());
            if (type.has_value()) 
            {
                configs.addConfig({entry.path(), type.value()});
            }
        }
    }
    return configs;
}

void ConfigFileCollection::print() const
{
    for (const auto& config : configs) 
    {
        std::cout << "Config File: " << config.getPath() << " type: " << toString(config.getType()) << '\n';
    }
    std::cout << std::endl;
}