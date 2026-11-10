#include "../agent_configs/config_files.h"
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

    // Check that only the agent config files are found
    EXPECT_EQ(configs.getConfigs().size(), 7);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "AGENTS.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "CLAUDE.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "GEMINI.md")) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile(tempDir / "NOT_AGENT.md")) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile(tempDir / "a/NOT_AGENT.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/AGENTS.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/CLAUDE.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/GEMINI.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "a/b/c/AGENTS.md")) > 0);

}

TEST(ConfigFilesTest, TestIsAgentConfig) {
    EXPECT_TRUE(isAgentConfig("AGENTS.md"));
    EXPECT_TRUE(isAgentConfig("CLAUDE.md"));
    EXPECT_TRUE(isAgentConfig("GEMINI.md"));
    EXPECT_FALSE(isAgentConfig("NOT_AGENT.md"));
}

TEST(ConfigFilesTest, TestUnique) {
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md"));
    configs.addConfig(ConfigFile("CLAUDE.md"));
    configs.addConfig(ConfigFile("AGENTS.md")); // Duplicate
    configs.addConfig(ConfigFile("test/AGENTS.md")); // Different path, same filename

    EXPECT_EQ(configs.getConfigs().size(), 3); // Should only have 3 unique entries
}

TEST(ConfigFilesTest, TestOrdering) 
{
    // Ordering is alphabetical
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("B.md"));
    configs.addConfig(ConfigFile("A.md"));
    configs.addConfig(ConfigFile("C.md"));
    configs.addConfig(ConfigFile("./claude/AGENTS.md"));

    auto it = configs.getConfigs().begin();
    EXPECT_EQ(it->getPath(), "./claude/AGENTS.md");
    ++it;
    EXPECT_EQ(it->getPath(), "A.md");
    ++it;
    EXPECT_EQ(it->getPath(), "B.md");
    ++it;
    EXPECT_EQ(it->getPath(), "C.md");
}