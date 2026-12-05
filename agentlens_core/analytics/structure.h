#pragma once
#include "../agent_configs/config_files.h"

#include <vector>
#include <map>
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
    std::uintmax_t nested = 0;
    std::uintmax_t maxLevel = 0;
};


class Structural
{
public:
    explicit Structural(const ConfigFileCollection& collection);

    const SizeStats& getSizeStats() const { return sizes; }
    const LocationStats& getLocationStats() const { return location; }

    const std::map<ConfigType, SizeStats>& getSizeByType() const { return sizesByType; }
    const std::map<ConfigType, LocationStats>& getLocationByType() const { return locationByType; }

    void print() const;

private:
    SizeStats sizes;
    LocationStats location;
    std::map<ConfigType, SizeStats> sizesByType;
    std::map<ConfigType, LocationStats> locationByType;

    void computeStats(const ConfigFileCollection& files);
    static SizeStats computeSizes(const std::set<ConfigFile, ConfigFileComparator>& all_files);
    static LocationStats computeLocations(const std::set<ConfigFile, ConfigFileComparator>& all_files);
};

extern void to_json(nlohmann::json& j, const SizeStats& stats);
extern void to_json(nlohmann::json& j, const LocationStats& stats);