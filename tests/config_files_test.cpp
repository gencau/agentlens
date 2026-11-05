#include "../agent_configs/config_files.h"
#include <fstream>
#include <gtest/gtest.h>

TEST(ConfigFilesTest, TestTraversal) {
    // Create a temporary directory for testing
    std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "config_test";
    std::filesystem::create_directory(tempDir);

    // Create some test config files
    std::vector<std::string> testFiles = {"AGENTS.md", "CLAUDE.md", "GEMINI.md", "NOT_AGENT.md"};
    for (const auto& filename : testFiles) {
        std::ofstream(tempDir / filename).put('a'); // Create a simple file
    }

    // Call the function to find configs
    ConfigFileCollection configs = findConfigs(tempDir);

    // Check that only the agent config files are found
    EXPECT_EQ(configs.getConfigs().size(), 3);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "AGENTS.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "CLAUDE.md")) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile(tempDir / "GEMINI.md")) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile(tempDir / "NOT_AGENT.md")) > 0);

    // Clean up the temporary directory
    std::filesystem::remove_all(tempDir);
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