#include "structure.h"

#include <algorithm>
#include <iostream>
#include <numeric>

Structural::Structural(const ConfigFileCollection& collection)
{
    computeStats(collection);
}

LocationStats Structural::computeLocations(const std::set<ConfigFile, ConfigFileComparator>& all_files)
{
    LocationStats stats;
    for (const auto& file : all_files)
    {
        // One named parent: begin() and end() must come from the same path object.
        const std::filesystem::path parent = file.getPath().parent_path();
        // empty parent: top-level file
        if (parent.empty())
            stats.atTopLevel++;
        else
            stats.nested++;

        std::uintmax_t depth = std::distance(parent.begin(), parent.end());
        if (depth > stats.maxLevel)
            stats.maxLevel = depth;
    }
    return stats;
}

SizeStats Structural::computeSizes(const std::set<ConfigFile, ConfigFileComparator>& all_files)
{
    SizeStats stats;
    if (all_files.empty())
        return stats;

    // Lambda comparator for ordering sizes
    auto bySize = [] (const ConfigFile& a, const ConfigFile& b) { return a.getSize() < b.getSize();};

    auto [smallest, largest] = std::minmax_element(all_files.begin(), all_files.end(), bySize);
    stats.minSize = smallest->getSize();
    stats.maxSize = largest->getSize();

    stats.totalSize = std::accumulate(all_files.begin(), all_files.end(), std::uintmax_t{0},
                                    [] (std::uintmax_t sum, const ConfigFile& file) {
                                        return sum + file.getSize();
                                    });

    stats.meanSize = stats.totalSize / all_files.size();

    std::vector<std::uintmax_t> size_v;
    size_v.reserve(all_files.size());

    for(const auto& file : all_files)
    {
        size_v.push_back(file.getSize());
    }
    // To compute the median, we need a sorted vector
    std::sort(size_v.begin(), size_v.end());

    std::uintmax_t n = size_v.size();
    stats.medianSize = n % 2 == 1 ? size_v[n / 2] : (size_v[n / 2 - 1] + size_v[n / 2]) / 2;

    return stats;
}

void Structural::computeStats(const ConfigFileCollection& files)
{
    const auto& all_files = files.getConfigs();

    sizes = computeSizes(all_files);
    location = computeLocations(all_files);

    std::map<ConfigType, std::set<ConfigFile, ConfigFileComparator>> byType;
    for (const auto &file : all_files)
        byType[file.getType()].insert(file);

    for (const auto& [type, files] : byType)
    {
        sizesByType[type] = computeSizes(files);
        locationByType[type] = computeLocations(files);   
    }        
}

void Structural::print() const
{
    std::cout << "Total size: " << sizes.totalSize << "\n";
    std::cout << "Min size: " << sizes.minSize << "\n";
    std::cout << "Max size: " << sizes.maxSize << "\n";
    std::cout << "Mean size: " << sizes.meanSize << "\n";
    std::cout << "Median size: " << sizes.medianSize << "\n";

    std::cout << "Top level files: " << location.atTopLevel << "\n";
    std::cout << "Nested files: " << location.nested << "\n";
    std::cout << "Max directory depth: " << location.maxLevel << "\n";
}

void to_json(nlohmann::json& j, const SizeStats& stats)
{
    j["total_size"] = stats.totalSize;
    j["min_size"] = stats.minSize;
    j["max_size"] = stats.maxSize;
    j["mean_size"] = stats.meanSize;
    j["median_size"] = stats.medianSize;
}

void to_json(nlohmann::json& j, const LocationStats& stats)
{
    j["top_level"] = stats.atTopLevel;
    j["nested"] = stats.nested;
    j["max_depth"] = stats.maxLevel;
}