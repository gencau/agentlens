#pragma once

#include <set>
#include <filesystem>

class ConfigFile {
    std::filesystem::path path;
    int level;
public:
    ConfigFile(const std::filesystem::path& p, int l) : path(p), level(l) {}
    const std::filesystem::path& getPath() const { return path; }
    int getLevel() const { return level; }
    std::string getFilename() const { return path.filename().string(); }
};

struct ConfigFileComparator
{
    bool operator()(const ConfigFile& lhs, const ConfigFile& rhs) const 
    {
        // first check for lower level, then alphabetical order of the path if levels are equal
        if (lhs.getLevel() != rhs.getLevel())
        {
            return lhs.getLevel() < rhs.getLevel();
        }
        return lhs.getPath() < rhs.getPath();
    }
};

class ConfigFileCollection {
    std::set<ConfigFile, ConfigFileComparator> configs;
public:
    ConfigFileCollection() = default;
    void addConfig(const ConfigFile& config) { configs.insert(config); }
    const std::set<ConfigFile, ConfigFileComparator>& getConfigs() const { return configs; }
    void print();
};

extern ConfigFileCollection findConfigs(const std::filesystem::path& root);
extern bool isAgentConfig(const std::string_view filename);
