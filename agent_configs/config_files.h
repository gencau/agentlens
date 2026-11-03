#pragma once

#include <vector>
#include <filesystem>

class ConfigFile {
    std::filesystem::path path;
public:
    ConfigFile(const std::filesystem::path& p) : path(p) {}
    const std::filesystem::path& getPath() const { return path; }
    std::string getFilename() const { return path.filename().string(); }
};

class ConfigFileCollection {
    std::vector<ConfigFile> configs;
public:
    ConfigFileCollection() = default;
    void addConfig(const ConfigFile& config) { configs.push_back(config); }
    const std::vector<ConfigFile>& getConfigs() const { return configs; }
    void print();
};

extern ConfigFileCollection findConfigs(const std::filesystem::path& root);
extern bool isAgentConfig(const std::string_view filename);
