#include "../analytics/introductions.h"

#include <gtest/gtest.h>
#include <initializer_list>
#include <utility>

namespace
{
// A file's history from (sha, date) pairs, newest first like GitHub's.
FileCommits history(std::initializer_list<std::pair<const char*, const char*>> commits,
                    FetchStatus status = FetchStatus::Complete)
{
    FileCommits file;
    for (const auto& [sha, date] : commits)
        file.commits.push_back(GitHubCommit{sha, date});
    file.status = status;
    return file;
}

const char* const JAN = "2025-01-10T10:00:00Z";
const char* const MAR = "2025-03-10T10:00:00Z";
const char* const JUN = "2025-06-10T10:00:00Z";
const char* const SEP = "2025-09-10T10:00:00Z";
}

TEST(TypeIntroductionTest, OldestCommitOfAnyFileOfTheType)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile("docs/CLAUDE.md", ConfigType::Context, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c3", SEP}, {"c2", JUN}}));
    commits.setFileCommits("docs/CLAUDE.md", history({{"c4", SEP}, {"c1", MAR}}));

    std::vector<TypeIntroduction> introductions = findTypeIntroductions(configs, commits);
    ASSERT_EQ(introductions.size(), 1);
    EXPECT_EQ(introductions[0].type, ConfigType::Context);
    EXPECT_EQ(introductions[0].path, "docs/CLAUDE.md");
    EXPECT_EQ(introductions[0].sha, "c1");
    EXPECT_EQ(introductions[0].date, MAR);
    EXPECT_TRUE(introductions[0].complete);
}

TEST(TypeIntroductionTest, OldestFirstThenTypeOrder)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile(".claude/skills/a/SKILL.md", ConfigType::Skill, 100));
    configs.addConfig(ConfigFile(".claude/commands/b.md", ConfigType::Command, 100));
    configs.addConfig(ConfigFile(".mcp.json", ConfigType::MCP, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", MAR}}));
    commits.setFileCommits(".claude/skills/a/SKILL.md", history({{"c1", JAN}}));
    commits.setFileCommits(".claude/commands/b.md", history({{"c3", JUN}}));
    commits.setFileCommits(".mcp.json", history({{"c2", MAR}}));   // same commit as AGENTS.md

    std::vector<TypeIntroduction> introductions = findTypeIntroductions(configs, commits);
    ASSERT_EQ(introductions.size(), 4);
    EXPECT_EQ(introductions[0].type, ConfigType::Skill);
    EXPECT_EQ(introductions[1].type, ConfigType::Context);   // Context comes before MCP
    EXPECT_EQ(introductions[2].type, ConfigType::MCP);
    EXPECT_EQ(introductions[3].type, ConfigType::Command);
}

TEST(TypeIntroductionTest, CutOffOrMissingHistoryIsIncomplete)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile(".claude/rules/a.md", ConfigType::Rule, 100));
    configs.addConfig(ConfigFile(".claude/rules/b.md", ConfigType::Rule, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", JUN}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAR}}, FetchStatus::Truncated));
    commits.setFileCommits(".claude/rules/a.md", history({{"c3", SEP}}));
    // .claude/rules/b.md: not fetched

    std::vector<TypeIntroduction> introductions = findTypeIntroductions(configs, commits);
    ASSERT_EQ(introductions.size(), 2);
    EXPECT_EQ(introductions[0].type, ConfigType::Context);
    EXPECT_FALSE(introductions[0].complete);
    EXPECT_EQ(introductions[1].type, ConfigType::Rule);
    EXPECT_FALSE(introductions[1].complete);
}

TEST(TypeIntroductionTest, TypesWithoutCommitsAreLeftOut)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile(".mcp.json", ConfigType::MCP, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c1", MAR}}));
    commits.setFileCommits(".mcp.json", history({}));

    std::vector<TypeIntroduction> introductions = findTypeIntroductions(configs, commits);
    ASSERT_EQ(introductions.size(), 1);
    EXPECT_EQ(introductions[0].type, ConfigType::Context);
}

TEST(TypeIntroductionTest, ToJson)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", JUN}, {"c1", MAR}}));

    const nlohmann::json j = findTypeIntroductions(configs, commits);
    const auto expected = nlohmann::json::parse(R"([
        {"type": "Context", "path": "AGENTS.md", "sha": "c1", "date": "2025-03-10T10:00:00Z", "complete": true}
    ])");
    EXPECT_EQ(j, expected);
}
