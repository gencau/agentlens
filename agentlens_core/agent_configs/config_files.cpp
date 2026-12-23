#include "config_files.h"

#include <iostream>
#include <array>
#include <algorithm>
#include <string_view>

ConfigFileCollection findConfigs(const std::filesystem::path& root)
{
    // First all the files, since finding plugins needs the whole list.
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) 
    {
        if (entry.is_regular_file()) 
            files.push_back(entry.path().lexically_relative(root));
    }
    const std::map<std::filesystem::path, ConfigType> types = classifyConfigs(files);

    ConfigFileCollection configs;
    for (const auto& [relativePath, type] : types)
    {
        configs.addConfig({relativePath, type, std::filesystem::file_size(root / relativePath)});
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

std::optional<ConfigFileCollection> from_json(const nlohmann::json& j)
{
    if (!j.is_array())
        return std::nullopt;

    ConfigFileCollection collection;
    for (const auto& entry : j)
    {
        if (!entry.is_object() ||
            !entry.contains("path") || !entry["path"].is_string() ||
            !entry.contains("type") || !entry["type"].is_string() ||
            !entry.contains("size") || !entry["size"].is_number_unsigned()) 
            return std::nullopt;

        auto type = configTypeFromString(entry["type"].get<std::string>());
        if (!type)
            return std::nullopt;

        collection.addConfig({entry["path"].get<std::string>(), *type, entry["size"].get<std::uintmax_t>()});
    }
    return collection;
}
