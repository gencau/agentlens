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
            auto relativePath = entry.path().lexically_relative(root);
            if (auto type = classifyConfig(relativePath)) 
            {
                configs.addConfig({relativePath, type.value(), entry.file_size()});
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

// Lets nlohmann::json convert a ConfigFile (and std::vector<ConfigFile>) automatically.
void to_json(nlohmann::json& j, const ConfigFile& f)
{
    j = nlohmann::json{
        {"path", f.getPath().string()},
        {"type", std::string(toString(f.getType()))},
        {"size", f.getSize()}
    };
}
