#include "../analytics/structure.h"

#include <cstdint>
#include <gtest/gtest.h>
#include <initializer_list>
#include <utility>

namespace
{
// Builds a collection from (path, size) pairs. 
ConfigFileCollection makeCollection(
    std::initializer_list<std::pair<const char *, std::uintmax_t>> files)
{
    ConfigFileCollection collection;
    for (const auto &[path, size] : files)
        collection.addConfig(ConfigFile(path, ConfigType::Context, size));
    return collection;
}
} // namespace

TEST(SizeStatsTest, EmptyCollectionIsAllZero)
{
    Structural structural(ConfigFileCollection{});
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 0u);
    EXPECT_EQ(stats.minSize, 0u);
    EXPECT_EQ(stats.maxSize, 0u);
    EXPECT_EQ(stats.meanSize, 0u);
    EXPECT_EQ(stats.medianSize, 0u);
}

TEST(SizeStatsTest, SingleFile)
{
    Structural structural(makeCollection({{"AGENTS.md", 42}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 42u);
    EXPECT_EQ(stats.minSize, 42u);
    EXPECT_EQ(stats.maxSize, 42u);
    EXPECT_EQ(stats.meanSize, 42u);
    EXPECT_EQ(stats.medianSize, 42u);
}

TEST(SizeStatsTest, OddCountMedianIsMiddleBySize)
{
    // Path order: 30, 10, 20  ->  size order: 10, 20, 30
    Structural structural(makeCollection({{"a/AGENTS.md", 30}, {"b/AGENTS.md", 10}, {"c/AGENTS.md", 20}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 60u);
    EXPECT_EQ(stats.minSize, 10u);
    EXPECT_EQ(stats.maxSize, 30u);
    EXPECT_EQ(stats.meanSize, 20u);
    EXPECT_EQ(stats.medianSize, 20u);
}

TEST(SizeStatsTest, EvenCountMedianAveragesTwoMiddleValues)
{
    // Path order: 100, 1, 4, 2 (unsorted middle would give (1 + 4) / 2 = 2)
    // Size order: 1, 2, 4, 100  ->  median (2 + 4) / 2 = 3
    Structural structural(makeCollection(
        {{"a/CLAUDE.md", 100}, {"b/CLAUDE.md", 1}, {"c/CLAUDE.md", 4}, {"d/CLAUDE.md", 2}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 107u);
    EXPECT_EQ(stats.minSize, 1u);
    EXPECT_EQ(stats.maxSize, 100u);
    EXPECT_EQ(stats.medianSize, 3u);
}

TEST(SizeStatsTest, MeanAndMedianRoundDown)
{
    // 107 / 4 = 26.75 and (3 + 4) / 2 = 3.5: integer stats truncate.
    Structural meanCase(makeCollection(
        {{"a/CLAUDE.md", 100}, {"b/CLAUDE.md", 2}, {"c/CLAUDE.md", 4}, {"d/CLAUDE.md", 1}}));
    EXPECT_EQ(meanCase.getSizeStats().meanSize, 26u);

    Structural medianCase(makeCollection({{"a/AGENTS.md", 3}, {"b/AGENTS.md", 4}}));
    EXPECT_EQ(medianCase.getSizeStats().medianSize, 3u);
}

TEST(SizeStatsTest, EmptyFilesCount)
{
    // A 0-byte AGENTS.md is a real file: it lowers the min and the mean.
    Structural structural(makeCollection({{"AGENTS.md", 0}, {"CLAUDE.md", 10}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.minSize, 0u);
    EXPECT_EQ(stats.maxSize, 10u);
    EXPECT_EQ(stats.meanSize, 5u);
    EXPECT_EQ(stats.medianSize, 5u);
}

TEST(SizeStatsTest, DuplicatePathCountedOnce)
{
    // The collection keeps one entry per path, so the duplicate doesn't change the stats.
    Structural structural(makeCollection({{"AGENTS.md", 10}, {"AGENTS.md", 10}, {"CLAUDE.md", 20}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 30u);
    EXPECT_EQ(stats.meanSize, 15u);
}

TEST(SizeStatsTest, TotalDoesNotOverflow32Bits)
{
    // 3 x 3 GB = 9 GB, more than fits in 32 bits: catches accumulating in int.
    const std::uintmax_t threeGB = 3'000'000'000u;
    Structural structural(
        makeCollection({{"a/AGENTS.md", threeGB}, {"b/AGENTS.md", threeGB}, {"c/AGENTS.md", threeGB}}));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 9'000'000'000u);
    EXPECT_EQ(stats.meanSize, threeGB);
}

TEST(SizeStatsTest, ToJson)
{
    Structural structural(makeCollection({{"a/AGENTS.md", 30}, {"b/AGENTS.md", 10}, {"c/AGENTS.md", 20}}));
    nlohmann::json j;
    to_json(j, structural.getSizeStats());

    EXPECT_EQ(j.at("total_size"), 60);
    EXPECT_EQ(j.at("min_size"), 10);
    EXPECT_EQ(j.at("max_size"), 30);
    EXPECT_EQ(j.at("mean_size"), 20);
    EXPECT_EQ(j.at("median_size"), 20);
    EXPECT_EQ(j.size(), 5u);
}
