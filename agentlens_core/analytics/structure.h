#pragma once
#include "../agent_configs/config_files.h"

#include <vector>
#include <nlohmann/json.hpp>

struct SizeStats
{
    std::uintmax_t totalSize = 0;
    std::uintmax_t meanSize = 0;
    std::uintmax_t medianSize = 0;
    std::uintmax_t minSize = 0;
    std::uintmax_t maxSize = 0;
};

struct LocationStats
{
    std::uintmax_t atTopLevel = 0;
    std::uintmax_t notAtTop = 0;
    std::uintmax_t maxLevel = 0;
};

struct TypeStats
{
    std::uintmax_t numTypes = 0;
    ConfigType mostCommon = ConfigType::Context;
    std::vector<ConfigType> typesUsed;
};

class Structural
{
public:
    explicit Structural(const ConfigFileCollection& collection);

    const SizeStats& getSizeStats() const { return stats; }

    void print() const;

private:
    ConfigFileCollection files;
    SizeStats stats;

    void computeStats();
};

extern void to_json(nlohmann::json& j, const SizeStats& stats);