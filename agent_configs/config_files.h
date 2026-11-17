#pragma once

#include "config_types.h"
#include <set>
#include <filesystem>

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
        if (lhs.getPath() != rhs.getPath())
        {
            return lhs.getPath() < rhs.getPath();
        }
        // If paths are the same, compare by type
        return lhs.getType() < rhs.getType();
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
