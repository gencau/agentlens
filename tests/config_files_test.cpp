#include "../agent_configs/config_files.h"
#include <fstream>
#include <gtest/gtest.h>

class TempDirectoryFixture : public ::testing::Test {
private:
    TempDirectoryFixture& operator=(const TempDirectoryFixture&) = delete;
protected:
    std::filesystem::path tempDir;

    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        tempDir = std::filesystem::temp_directory_path() / (std::string("agentlens_") + info->name());
        // No throwing
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec); // Clean up if it already exists
        if (ec)
        {
            std::cerr << "Failed to remove existing temp directory: " << ec.message() << std::endl;
        }
        std::filesystem::create_directory(tempDir);
    }

    void createFile(const std::filesystem::path& relative) {
        auto full = tempDir / relative;
        std::filesystem::create_directories(full.parent_path());
        std::ofstream(full).put('a'); // Create a simple file
    }
    void TearDown() override {
        // No throwing
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        if (ec) 
        {
            std::cerr << "Failed to remove temp directory: " << ec.message() << std::endl;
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