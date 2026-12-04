#include "structure.h"

#include <algorithm>
#include <iostream>
#include <numeric>

Structural::Structural(const ConfigFileCollection& collection) :
    files(collection)
{
    computeStats();
}
void Structural::computeStats()
{
    const auto& all_files = files.getConfigs();
    if (all_files.empty())
    {
        stats = {};
        return;
    }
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

    std::vector<std::uintmax_t> sizes;
    sizes.reserve(all_files.size());

    for(const auto& file : all_files)
    {
        sizes.push_back(file.getSize());
    }
    // To compute the median, we need a sorted vector
    std::sort(sizes.begin(), sizes.end());

    std::uintmax_t n = sizes.size();
    stats.medianSize = n % 2 == 1 ? sizes[n / 2] : (sizes[n / 2 - 1] + sizes[n / 2]) / 2;
}

void Structural::print() const
{
    std::cout << "Total size: " << stats.totalSize << "\n";
    std::cout << "Min size: " << stats.minSize << "\n";
    std::cout << "Max size: " << stats.maxSize << "\n";
    std::cout << "Mean size: " << stats.meanSize << "\n";
    std::cout << "Median size: " << stats.medianSize << "\n";
}

void to_json(nlohmann::json& j, const SizeStats& stats)
{
    j["total_size"] = stats.totalSize;
    j["min_size"] = stats.minSize;
    j["max_size"] = stats.maxSize;
    j["mean_size"] = stats.meanSize;
    j["median_size"] = stats.medianSize;
}