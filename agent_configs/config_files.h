#pragma once

#include <vector>
#include <filesystem>

class ConfigFile {
    std::filesystem::path path;
    std::string filename;
public:
    ConfigFile(const std::filesystem::path& p, std::string_view f) : path(p), filename(f) {}
    const std::filesystem::path& getPath() const { return path; }
    std::string_view getFilename() const { return filename; }
};

class ConfigFileCollection {
    std::vector<ConfigFile> configs;
public:
    ConfigFileCollection() = default;
    ConfigFileCollection(ConfigFileCollection&& other) noexcept : configs(std::move(other.configs)) {}
    ConfigFileCollection& operator=(ConfigFileCollection&& other) noexcept 
    {
        if (this != &other) 
        {
            configs = std::move(other.configs);
        }
        return *this;
    }
    void addConfig(const ConfigFile& config) { configs.push_back(config); }
    const std::vector<ConfigFile>& getConfigs() const { return configs; }
    void print();
};

extern ConfigFileCollection findConfigs(const std::filesystem::path& root);
extern bool isAgentConfig(const std::string_view filename);
