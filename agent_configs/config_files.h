#pragma once

#include <set>
#include <filesystem>

class ConfigFile {
    std::filesystem::path path;
    int level;
public:
    ConfigFile(const std::filesystem::path& p) : path(p), level(0) {}
    const std::filesystem::path& getPath() const { return path; }
    int getLevel() const { return level; }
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
extern bool isAgentConfig(const std::string_view filename);
