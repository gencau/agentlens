#include "../analytics/structure.h"

#include <algorithm>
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

// Builds a collection from paths only, for tests where sizes don't matter.
ConfigFileCollection makePaths(std::initializer_list<const char *> paths)
{
    ConfigFileCollection collection;
    for (const char *path : paths)
        collection.addConfig(ConfigFile(path, ConfigType::Context, 1));
    return collection;
}

// Builds a collection with explicit types.
ConfigFileCollection makeTyped(std::initializer_list<ConfigFile> files)
{
    ConfigFileCollection collection;
    for (const auto &file : files)
        collection.addConfig(file);
    return collection;
}

// Two Context files and three Skill files with known stats per type.
ConfigFileCollection mixedTypes()
{
    return makeTyped({
        ConfigFile("AGENTS.md", ConfigType::Context, 10),
        ConfigFile("docs/CLAUDE.md", ConfigType::Context, 30),
        ConfigFile(".claude/skills/a/SKILL.md", ConfigType::Skill, 100),
        ConfigFile(".claude/skills/b/SKILL.md", ConfigType::Skill, 600),
        ConfigFile(".claude/skills/c/SKILL.md", ConfigType::Skill, 200),
    });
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

TEST(SizeStatsTest, SymlinksAreLeftOut)
{
    // CLAUDE.md -> AGENTS.md: its 9 bytes are the link's target path, not instructions.
    Structural structural(makeTyped({
        ConfigFile("AGENTS.md", ConfigType::Context, 100),
        ConfigFile("CLAUDE.md", ConfigType::Context, 9, true),
        ConfigFile("docs/AGENTS.md", ConfigType::Context, 300),
    }));
    const SizeStats &stats = structural.getSizeStats();

    EXPECT_EQ(stats.totalSize, 400u);
    EXPECT_EQ(stats.minSize, 100u);
    EXPECT_EQ(stats.maxSize, 300u);
    EXPECT_EQ(stats.meanSize, 200u);
    EXPECT_EQ(stats.medianSize, 200u);

    // Location still counts the link: it is a config file in that place.
    EXPECT_EQ(structural.getLocationStats().atTopLevel, 2u);
}

TEST(SizeStatsTest, OnlySymlinksIsAllZero)
{
    Structural structural(makeTyped({ConfigFile("CLAUDE.md", ConfigType::Context, 9, true)}));
    EXPECT_EQ(structural.getSizeStats().totalSize, 0u);
    EXPECT_EQ(structural.getSizeStats().maxSize, 0u);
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

// ---- Location ---------------------------------------------------------------

TEST(LocationStatsTest, EmptyCollectionIsAllZero)
{
    Structural structural(ConfigFileCollection{});
    const LocationStats &stats = structural.getLocationStats();

    EXPECT_EQ(stats.atTopLevel, 0u);
    EXPECT_EQ(stats.nested, 0u);
    EXPECT_EQ(stats.maxLevel, 0u);
}

TEST(LocationStatsTest, TopLevelFilesHaveDepthZero)
{
    Structural structural(makePaths({"AGENTS.md", "CLAUDE.md"}));
    const LocationStats &stats = structural.getLocationStats();

    EXPECT_EQ(stats.atTopLevel, 2u);
    EXPECT_EQ(stats.nested, 0u);
    EXPECT_EQ(stats.maxLevel, 0u);
}

TEST(LocationStatsTest, NestedFilesCountTheirFolders)
{
    // Also a regression test: computing the depth over two separate parent_path()
    // temporaries looped forever here.
    Structural structural(makePaths({"AGENTS.md", "docs/AGENTS.md", "a/b/c/CLAUDE.md"}));
    const LocationStats &stats = structural.getLocationStats();

    EXPECT_EQ(stats.atTopLevel, 1u);
    EXPECT_EQ(stats.nested, 2u);
    EXPECT_EQ(stats.maxLevel, 3u);
}

TEST(LocationStatsTest, MaxDepthIsTheDeepestNotTheLast)
{
    // Path order puts the deepest file first: a shallower file after it must not lower the max.
    Structural structural(makePaths({"a/b/c/d/AGENTS.md", "z/AGENTS.md"}));

    EXPECT_EQ(structural.getLocationStats().maxLevel, 4u);
}

TEST(LocationStatsTest, HiddenFoldersCountLikeAnyOther)
{
    // .claude / skills / my-skill
    Structural structural(makePaths({".claude/skills/my-skill/SKILL.md"}));
    const LocationStats &stats = structural.getLocationStats();

    EXPECT_EQ(stats.nested, 1u);
    EXPECT_EQ(stats.maxLevel, 3u);
}

TEST(LocationStatsTest, ToJson)
{
    Structural structural(makePaths({"AGENTS.md", "docs/AGENTS.md", "a/b/c/CLAUDE.md"}));
    nlohmann::json j;
    to_json(j, structural.getLocationStats());

    EXPECT_EQ(j.at("top_level"), 1);
    EXPECT_EQ(j.at("nested"), 2);
    EXPECT_EQ(j.at("max_depth"), 3);
    EXPECT_EQ(j.size(), 3u);
}

// ---- Per type ---------------------------------------------------------------

TEST(ByTypeTest, EmptyCollectionHasNoTypes)
{
    Structural structural(ConfigFileCollection{});

    EXPECT_TRUE(structural.getSizeByType().empty());
    EXPECT_TRUE(structural.getLocationByType().empty());
}

TEST(ByTypeTest, OnlyTypesPresentGetAnEntry)
{
    Structural structural(makePaths({"AGENTS.md", "docs/CLAUDE.md"}));   // all Context

    ASSERT_EQ(structural.getSizeByType().size(), 1u);
    ASSERT_EQ(structural.getLocationByType().size(), 1u);
    EXPECT_EQ(structural.getSizeByType().count(ConfigType::Context), 1u);
    EXPECT_EQ(structural.getSizeByType().count(ConfigType::Skill), 0u);
}

TEST(ByTypeTest, SizeStatsUseOnlyThatTypesFiles)
{
    Structural structural(mixedTypes());
    const auto &byType = structural.getSizeByType();
    ASSERT_EQ(byType.size(), 2u);

    const SizeStats &context = byType.at(ConfigType::Context);   // 10, 30
    EXPECT_EQ(context.totalSize, 40u);
    EXPECT_EQ(context.minSize, 10u);
    EXPECT_EQ(context.maxSize, 30u);
    EXPECT_EQ(context.meanSize, 20u);
    EXPECT_EQ(context.medianSize, 20u);

    const SizeStats &skill = byType.at(ConfigType::Skill);       // 100, 200, 600
    EXPECT_EQ(skill.totalSize, 900u);
    EXPECT_EQ(skill.minSize, 100u);
    EXPECT_EQ(skill.maxSize, 600u);
    EXPECT_EQ(skill.meanSize, 300u);
    EXPECT_EQ(skill.medianSize, 200u);
}

TEST(ByTypeTest, LocationStatsUseOnlyThatTypesFiles)
{
    Structural structural(mixedTypes());
    const auto &byType = structural.getLocationByType();
    ASSERT_EQ(byType.size(), 2u);

    const LocationStats &context = byType.at(ConfigType::Context);   // AGENTS.md, docs/CLAUDE.md
    EXPECT_EQ(context.atTopLevel, 1u);
    EXPECT_EQ(context.nested, 1u);
    EXPECT_EQ(context.maxLevel, 1u);

    const LocationStats &skill = byType.at(ConfigType::Skill);       // .claude/skills/<name>/SKILL.md
    EXPECT_EQ(skill.atTopLevel, 0u);
    EXPECT_EQ(skill.nested, 3u);
    EXPECT_EQ(skill.maxLevel, 3u);
}

TEST(ByTypeTest, OverallStatsStillCoverAllTypes)
{
    Structural structural(mixedTypes());   // sizes 10, 30, 100, 200, 600
    const SizeStats &size = structural.getSizeStats();
    const LocationStats &location = structural.getLocationStats();

    EXPECT_EQ(size.totalSize, 940u);
    EXPECT_EQ(size.minSize, 10u);
    EXPECT_EQ(size.maxSize, 600u);
    EXPECT_EQ(size.medianSize, 100u);
    EXPECT_EQ(location.atTopLevel, 1u);
    EXPECT_EQ(location.nested, 4u);
    EXPECT_EQ(location.maxLevel, 3u);
}

TEST(ByTypeTest, TypesAddUpToTheOverallStats)
{
    Structural structural(mixedTypes());

    std::uintmax_t total = 0, top = 0, nested = 0, deepest = 0;
    for (const auto &[type, stats] : structural.getSizeByType())
        total += stats.totalSize;
    for (const auto &[type, stats] : structural.getLocationByType())
    {
        top += stats.atTopLevel;
        nested += stats.nested;
        deepest = std::max(deepest, stats.maxLevel);
    }

    EXPECT_EQ(total, structural.getSizeStats().totalSize);
    EXPECT_EQ(top, structural.getLocationStats().atTopLevel);
    EXPECT_EQ(nested, structural.getLocationStats().nested);
    EXPECT_EQ(deepest, structural.getLocationStats().maxLevel);
}
