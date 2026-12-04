#include "../agent_configs/config_files.h"
#include "../agent_configs/config_types.h"
#include <fstream>
#include <algorithm>
#include <gtest/gtest.h>

namespace {
    int testID = 0;
}

class TempDirectoryFixture : public ::testing::Test {
protected:
    std::filesystem::path tempDir;

    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        std::string testName = info->test_suite_name();
        testName += "_" + std::string(info->name());
        std::replace(testName.begin(), testName.end(), '/', '_'); // Replace slashes in test name

        for (int i = 0; i < 100; ++i) 
        {
            std::filesystem::path testDir = std::filesystem::temp_directory_path() / (std::string("agentlens_") + 
                testName + "_" + std::to_string(testID));
            std::error_code ec;
            bool success = std::filesystem::create_directory(testDir, ec);
            if (success) {
                tempDir = testDir;
                break;
            }
            else if (ec) {
                FAIL() << "Failed to create temp directory: " << ec.message();
                break;
            }
            ++testID;
        }
        if (tempDir.empty()) {
            FAIL() << "Failed to create a unique temp directory after 100 attempts.";
        }
    }

    void createFile(const std::filesystem::path& relative) {
        auto full = tempDir / relative;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream(full).put('a'); // Create a simple file
    }

    void createAgentFile(const std::filesystem::path& relative)
    {
        auto full = tempDir / relative;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream(full) << "# Agent instructions\nUse 4 spaces.\nBe nice to people.\nDo not take over the world.";
    }
    void TearDown() override {
        if (tempDir.empty()) return; // Nothing to clean up
        
        // No throwing
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        if (ec) 
        {
            ADD_FAILURE() << "Failed to remove temp directory: " << ec.message();
        }
    }
};

TEST_F(TempDirectoryFixture, TestTraversal) {

    for (const char* name : {"AGENTS.md", "CLAUDE.md", "GEMINI.md", "NOT_AGENT.md", 
                             "a/AGENTS.md", "a/NOT_AGENT.md", "a/b/CLAUDE.md", "a/b/GEMINI.md", "a/b/c/AGENTS.md"}) 
    {
        createFile(name);
    }

    // Call the function to find configs
    ConfigFileCollection configs = findConfigs(tempDir);
    ConfigType type = ConfigType::Context; // default value, change this

    createAgentFile("z/CLAUDE.md");
    std::filesystem::path fileOnDisk(tempDir / "z/CLAUDE.md");
    std::error_code ec;
    std::uintmax_t size = std::filesystem::file_size(fileOnDisk, ec);
    ConfigFile f(fileOnDisk, ConfigType::Context, size);

    EXPECT_EQ(f.getSize(), size);

    // Error, no file there
    std::filesystem::remove(fileOnDisk);
    size = std::filesystem::file_size(fileOnDisk, ec);
    ASSERT_NE(ec.value(), 0);

    auto it = configs.getConfigs().find(ConfigFile(tempDir / "AGENTS.md", type, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getSize(), 1u);

    // Check that only the agent config files are found
    EXPECT_EQ(configs.getConfigs().size(), 7);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "AGENTS.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "CLAUDE.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "GEMINI.md", type, 0)) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile(tempDir / "NOT_AGENT.md", type, 0)) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile(tempDir / "a/NOT_AGENT.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/AGENTS.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/CLAUDE.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/GEMINI.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/c/AGENTS.md", type, 0)) > 0);

    // Every file found on disk should carry its real size.
    for (const auto& config : configs.getConfigs())
    {
        EXPECT_GT(config.getSize(), 0u) << config.getPath();
    }

}

TEST(ConfigFilesTest, TestUnique) {
    ConfigFileCollection configs;
    ConfigType type = ConfigType::Context;
    configs.addConfig(ConfigFile("AGENTS.md", type, 0));
    configs.addConfig(ConfigFile("CLAUDE.md", type, 0));
    configs.addConfig(ConfigFile("AGENTS.md", type, 0)); // Duplicate
    configs.addConfig(ConfigFile("test/AGENTS.md", type, 0)); // Different path, same filename

    EXPECT_EQ(configs.getConfigs().size(), 3); // Should only have 3 unique entries
}

TEST(ConfigFilesTest, TestOrdering) 
{
    // Ordering is alphabetical
    ConfigFileCollection configs;
    ConfigType type = ConfigType::Context;
    configs.addConfig(ConfigFile("B.md", type, 0));
    configs.addConfig(ConfigFile("A.md", type, 0));
    configs.addConfig(ConfigFile("C.md", type, 0));
    configs.addConfig(ConfigFile("./claude/AGENTS.md", type, 0));

    auto it = configs.getConfigs().begin();
    EXPECT_EQ(it->getPath(), "./claude/AGENTS.md");
    ++it;
    EXPECT_EQ(it->getPath(), "A.md");
    ++it;
    EXPECT_EQ(it->getPath(), "B.md");
    ++it;
    EXPECT_EQ(it->getPath(), "C.md");
}

TEST(ConfigTypeTest, TestConfigType) {
    std::optional<ConfigType> type = classifyConfig("AGENTS.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Context);

    type = classifyConfig("CLAUDE.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Context);

    type = classifyConfig("GEMINI.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Context);
    
    type = classifyConfig("NOT_AGENT.md");
    EXPECT_FALSE(type.has_value());

    type = classifyConfig(".claude/skills/SKILL.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Skill);

    type = classifyConfig(".claude/SKILL.md");
    EXPECT_FALSE(type.has_value());

    type = classifyConfig(".claude/skills/my-skill/SKILL.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Skill);

    type = classifyConfig(".gemini/skills/SKILL.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Skill);

    type = classifyConfig(".agents/skills/the-skill/SKILL.md");
    EXPECT_TRUE(type.has_value());
    EXPECT_EQ(type.value(), ConfigType::Skill);
}
