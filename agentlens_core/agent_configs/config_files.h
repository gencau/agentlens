#pragma once

#include "config_types.h"
#include <set>
#include <filesystem>
#include <nlohmann/json.hpp>

class ConfigFile {
    std::filesystem::path path;
    ConfigType type;
public:
    ConfigFile(const std::filesystem::path& p, ConfigType t) : path(p), type(t) {}
    const std::filesystem::path& getPath() const { return path; }
    ConfigType getType() const { return type; }
    std::string getFilename() const { return path.filename().string(); }
};

struct ConfigFileComparator
{
    bool operator()(const ConfigFile& lhs, const ConfigFile& rhs) const 
    {
        // check alphabetical order of the paths 
        return lhs.getPath() < rhs.getPath();
    }
};

class ConfigFileCollection {
    std::set<ConfigFile, ConfigFileComparator> configs;
public:
    ConfigFileCollection() = default;
    void addConfig(const ConfigFile& config) { configs.insert(config); }
    const std::set<ConfigFile, ConfigFileComparator>& getConfigs() const { return configs; }
    void print() const;
};

extern ConfigFileCollection findConfigs(const std::filesystem::path& root);
extern void to_json(nlohmann::json& j, const ConfigFile& file);