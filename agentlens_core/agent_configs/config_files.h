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
    bool symlink;   // a link to another file, e.g. CLAUDE.md -> AGENTS.md
    Agents writtenFor;  // whose format it is, 0 for an open standard (see ClassifiedConfig)
    Agents readBy;      // every agent that reads it
    std::string blobSha;  // git's id for its content, "" if unknown (e.g. a local folder)
    std::string symlinkTarget;  // where a link points, as written in it ("../AGENTS.md"); "" if unknown
public:
    ConfigFile(const std::filesystem::path& p, ConfigType t, std::uintmax_t size,
               bool isSymlink = false, Agents forAgents = 0, Agents readByAgents = 0,
               const std::string& contentSha = "")
        : path(p), type(t), fileSize(size), symlink(isSymlink),
          writtenFor(forAgents), readBy(readByAgents), blobSha(contentSha) {}
    const std::filesystem::path& getPath() const { return path; }
    ConfigType getType() const { return type; }
    std::string getFilename() const { return path.filename().string(); }
    std::uintmax_t getSize() const { return fileSize; }
    bool isSymlink() const { return symlink; }
    Agents getWrittenFor() const { return writtenFor; }
    Agents getReadBy() const { return readBy; }
    const std::string& getBlobSha() const { return blobSha; }
    const std::string& getSymlinkTarget() const { return symlinkTarget; }
    void setSymlinkTarget(const std::string& target) { symlinkTarget = target; }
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