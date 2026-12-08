#pragma once

#include "config_types.h"
#include <set>
#include <filesystem>
#include <optional>
#include <cstdint>
#include <nlohmann/json.hpp>

class ConfigFile {
    std::filesystem::path path;
    ConfigType type;
    uintmax_t fileSize;
public:
    ConfigFile(const std::filesystem::path& p, ConfigType t, std::uintmax_t size) : path(p), type(t), fileSize(size) {}
    const std::filesystem::path& getPath() const { return path; }
    ConfigType getType() const { return type; }
    std::string getFilename() const { return path.filename().string(); }
    std::uintmax_t getSize() const { return fileSize; }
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
extern std::optional<ConfigFileCollection> from_json(const nlohmann::json& j);