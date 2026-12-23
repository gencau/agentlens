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

    auto it = configs.getConfigs().find(ConfigFile("AGENTS.md", type, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getSize(), 1u);

    // Check that only the agent config files are found
    EXPECT_EQ(configs.getConfigs().size(), 7);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("AGENTS.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("CLAUDE.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("GEMINI.md", type, 0)) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile("NOT_AGENT.md", type, 0)) > 0);
    EXPECT_FALSE(configs.getConfigs().count(ConfigFile("a/NOT_AGENT.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("a/AGENTS.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("a/b/CLAUDE.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("a/b/GEMINI.md", type, 0)) > 0);
    EXPECT_TRUE(configs.getConfigs().count(ConfigFile("a/b/c/AGENTS.md", type, 0)) > 0);

    // Every file found on disk should carry its real size.
    for (const auto& config : configs.getConfigs())
    {
        EXPECT_GT(config.getSize(), 0u) << config.getPath();
    }

}

// findConfigs must look at the whole folder before classifying: a plugin's
// commands/review.md is only configuration because of the plugin.json next to it.
TEST_F(TempDirectoryFixture, TestTraversalFindsPluginFiles) {
    for (const char* name : {"CLAUDE.md", "README.md",
                             "plugins/legal/.claude-plugin/plugin.json",
                             "plugins/legal/commands/review.md",
                             "plugins/legal/skills/nda/SKILL.md",
                             "plugins/legal/README.md",
                             "commands/review.md"})          // no plugin here: not configuration
    {
        createFile(name);
    }

    ConfigFileCollection configs = findConfigs(tempDir);
    EXPECT_EQ(configs.getConfigs().size(), 4);

    // The collection is sorted by path only, so any type finds the file.
    auto it = configs.getConfigs().find(ConfigFile("plugins/legal/commands/review.md", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getType(), ConfigType::Plugin);
    EXPECT_EQ(it->getSize(), 1u);   // the real size from disk

    it = configs.getConfigs().find(ConfigFile("plugins/legal/skills/nda/SKILL.md", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getType(), ConfigType::Plugin);

    it = configs.getConfigs().find(ConfigFile("plugins/legal/.claude-plugin/plugin.json", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getType(), ConfigType::Plugin);

    it = configs.getConfigs().find(ConfigFile("CLAUDE.md", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_EQ(it->getType(), ConfigType::Context);

    EXPECT_EQ(configs.getConfigs().count(ConfigFile("commands/review.md", ConfigType::Context, 0)), 0);
    EXPECT_EQ(configs.getConfigs().count(ConfigFile("plugins/legal/README.md", ConfigType::Context, 0)), 0);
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

// One test per type: each agent's paths, then paths that look close but aren't configuration.

TEST(ConfigTypeTest, TestContextFiles) {
    EXPECT_EQ(classifyConfig("AGENTS.override.md"), ConfigType::Context);            // Codex
    EXPECT_EQ(classifyConfig("CLAUDE.local.md"), ConfigType::Context);               // Claude
    EXPECT_EQ(classifyConfig("packages/web/AGENTS.md"), ConfigType::Context);        // any folder
    EXPECT_EQ(classifyConfig(".claude/CLAUDE.md"), ConfigType::Context);
    EXPECT_EQ(classifyConfig(".github/copilot-instructions.md"), ConfigType::Context); // Copilot

    EXPECT_FALSE(classifyConfig("docs/copilot-instructions.md").has_value());        // not in .github
}

TEST(ConfigTypeTest, TestCommandFiles) {
    EXPECT_EQ(classifyConfig(".claude/commands/review.md"), ConfigType::Command);          // Claude
    EXPECT_EQ(classifyConfig(".claude/commands/frontend/component.md"), ConfigType::Command); // namespaced
    EXPECT_EQ(classifyConfig(".gemini/commands/git/commit.toml"), ConfigType::Command);    // Gemini
    EXPECT_EQ(classifyConfig(".github/prompts/explain.prompt.md"), ConfigType::Command);   // Copilot

    EXPECT_FALSE(classifyConfig("docs/commands/review.md").has_value());     // not under .claude
    EXPECT_FALSE(classifyConfig(".gemini/commands/commit.md").has_value());  // Gemini commands are .toml
    EXPECT_FALSE(classifyConfig(".github/prompts/README.md").has_value());   // not a .prompt.md
}

TEST(ConfigTypeTest, TestSubagentFiles) {
    EXPECT_EQ(classifyConfig(".claude/agents/reviewer.md"), ConfigType::Subagent);          // Claude
    EXPECT_EQ(classifyConfig(".claude/agents/team/reviewer.md"), ConfigType::Subagent);     // subfolders allowed
    EXPECT_EQ(classifyConfig(".codex/agents/reviewer.toml"), ConfigType::Subagent);         // Codex
    EXPECT_EQ(classifyConfig(".gemini/agents/reviewer.md"), ConfigType::Subagent);          // Gemini
    EXPECT_EQ(classifyConfig(".github/agents/reviewer.agent.md"), ConfigType::Subagent);    // Copilot
    EXPECT_EQ(classifyConfig(".github/chatmodes/plan.chatmode.md"), ConfigType::Subagent);  // Copilot, older
    EXPECT_EQ(classifyConfig("apps/api/.claude/agents/db.md"), ConfigType::Subagent);       // in a subproject

    EXPECT_FALSE(classifyConfig(".gemini/agents/team/reviewer.md").has_value());  // Gemini: no subfolders
    EXPECT_FALSE(classifyConfig(".claude/skills/x/agents/a.md").has_value());     // "agents" not right after .claude
}

TEST(ConfigTypeTest, TestSkillFilesInEveryAgentFolder) {
    EXPECT_EQ(classifyConfig(".codex/skills/deploy/SKILL.md"), ConfigType::Skill);
    EXPECT_EQ(classifyConfig(".github/skills/deploy/SKILL.md"), ConfigType::Skill);
    EXPECT_EQ(classifyConfig("apps/web/.claude/skills/deploy/SKILL.md"), ConfigType::Skill);

    EXPECT_FALSE(classifyConfig("skills/deploy/SKILL.md").has_value());               // no agent folder
    EXPECT_FALSE(classifyConfig(".claude/skills/deploy/README.md").has_value());      // only SKILL.md counts
}

TEST(ConfigTypeTest, TestSettingsFiles) {
    EXPECT_EQ(classifyConfig(".claude/settings.json"), ConfigType::Settings);              // Claude
    EXPECT_EQ(classifyConfig(".claude/settings.local.json"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".codex/config.toml"), ConfigType::Settings);                 // Codex
    EXPECT_EQ(classifyConfig(".gemini/settings.json"), ConfigType::Settings);              // Gemini
    EXPECT_EQ(classifyConfig(".github/copilot/settings.json"), ConfigType::Settings);      // Copilot
    EXPECT_EQ(classifyConfig(".github/workflows/copilot-setup-steps.yml"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".codex/rules/default.rules"), ConfigType::Settings);         // Codex permissions
    EXPECT_EQ(classifyConfig(".gemini/policies/shell.toml"), ConfigType::Settings);        // Gemini permissions

    EXPECT_FALSE(classifyConfig("settings.json").has_value());                    // no agent folder
    EXPECT_FALSE(classifyConfig(".claude/my-settings.json").has_value());         // exact name only
    EXPECT_FALSE(classifyConfig(".claude/sub/settings.json").has_value());        // directly in .claude only
    EXPECT_FALSE(classifyConfig(".github/workflows/ci.yml").has_value());
}

TEST(ConfigTypeTest, TestHookFiles) {
    EXPECT_EQ(classifyConfig(".codex/hooks.json"), ConfigType::Hook);             // Codex
    EXPECT_EQ(classifyConfig(".github/hooks/format.json"), ConfigType::Hook);     // Copilot

    EXPECT_FALSE(classifyConfig(".claude/hooks/format.sh").has_value());          // a hook script, not configuration
}

TEST(ConfigTypeTest, TestRuleFiles) {
    EXPECT_EQ(classifyConfig(".claude/rules/testing.md"), ConfigType::Rule);                        // Claude
    EXPECT_EQ(classifyConfig(".claude/rules/frontend/react.md"), ConfigType::Rule);                 // subfolders allowed
    EXPECT_EQ(classifyConfig(".github/instructions/python.instructions.md"), ConfigType::Rule);     // Copilot
    EXPECT_EQ(classifyConfig(".github/instructions/api/routes.instructions.md"), ConfigType::Rule);

    EXPECT_FALSE(classifyConfig(".github/instructions/notes.md").has_value());    // not an .instructions.md
    EXPECT_EQ(classifyConfig(".codex/rules/default.rules"), ConfigType::Settings); // permission policy, not a rule
}

TEST(ConfigTypeTest, TestMcpFiles) {
    EXPECT_EQ(classifyConfig(".mcp.json"), ConfigType::MCP);                  // Claude, Copilot CLI
    EXPECT_EQ(classifyConfig("services/api/.mcp.json"), ConfigType::MCP);
    EXPECT_EQ(classifyConfig(".github/mcp.json"), ConfigType::MCP);           // Copilot CLI
    EXPECT_EQ(classifyConfig(".vscode/mcp.json"), ConfigType::MCP);           // Copilot in VS Code

    EXPECT_FALSE(classifyConfig("mcp.json").has_value());                     // needs .github or .vscode
}

// Plugin files are only plugin files next to their manifest, so these tests give
// classifyConfigs a whole repository. at() fails the test if a path is missing;
// count() == 0 means the path is not configuration.

TEST(ConfigTypeTest, TestClaudePluginFiles) {
    const std::map<std::filesystem::path, ConfigType> configs = classifyConfigs({
        "plugins/legal/.claude-plugin/plugin.json",
        ".claude-plugin/marketplace.json",
        "plugins/legal/commands/review.md",
        "plugins/legal/agents/contracts.md",
        "plugins/legal/skills/nda/SKILL.md",
        "plugins/legal/hooks/hooks.json",
        "plugins/legal/.mcp.json",
        "plugins/legal/README.md",
        "plugins/legal/docs/commands/review.md",
        "plugins/other/commands/review.md",
        "commands/review.md",
        "CLAUDE.md",
        ".claude/commands/review.md",
    });

    EXPECT_EQ(configs.at("plugins/legal/.claude-plugin/plugin.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at(".claude-plugin/marketplace.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/commands/review.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/agents/contracts.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/skills/nda/SKILL.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/hooks/hooks.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/.mcp.json"), ConfigType::Plugin);  // not MCP

    // Not plugin files: outside the plugin, or not at the top of it.
    EXPECT_EQ(configs.count("plugins/legal/README.md"), 0);
    EXPECT_EQ(configs.count("plugins/legal/docs/commands/review.md"), 0);
    EXPECT_EQ(configs.count("plugins/other/commands/review.md"), 0);
    EXPECT_EQ(configs.count("commands/review.md"), 0);

    // The project's own configuration next to the plugin keeps its type.
    EXPECT_EQ(configs.at("CLAUDE.md"), ConfigType::Context);
    EXPECT_EQ(configs.at(".claude/commands/review.md"), ConfigType::Command);
}

TEST(ConfigTypeTest, TestGeminiExtensionAtRepositoryRoot) {
    const std::map<std::filesystem::path, ConfigType> configs = classifyConfigs({
        "gemini-extension.json",
        "GEMINI.md",
        "commands/deploy/staging.toml",
        "src/GEMINI.md",
        ".gemini/commands/deploy.toml",
    });

    EXPECT_EQ(configs.at("gemini-extension.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("GEMINI.md"), ConfigType::Plugin);            // not Context
    EXPECT_EQ(configs.at("commands/deploy/staging.toml"), ConfigType::Plugin);

    // A GEMINI.md deeper in the repository is ordinary context.
    EXPECT_EQ(configs.at("src/GEMINI.md"), ConfigType::Context);
    // The repository's own .gemini folder is not the extension's.
    EXPECT_EQ(configs.at(".gemini/commands/deploy.toml"), ConfigType::Command);

    // Without the extension's manifest, its folders are ordinary folders.
    EXPECT_FALSE(classifyConfig("commands/deploy/staging.toml").has_value());
    EXPECT_EQ(classifyConfig("GEMINI.md"), ConfigType::Context);
}

TEST(ConfigTypeTest, TestPlainPluginJsonNeedsPluginFiles) {
    // Agent Plugins format: a plugin.json with a skill next to it is a plugin...
    const std::map<std::filesystem::path, ConfigType> plugin = classifyConfigs({
        "plugins/review/plugin.json",
        "plugins/review/skills/review/SKILL.md",
    });
    EXPECT_EQ(plugin.at("plugins/review/plugin.json"), ConfigType::Plugin);
    EXPECT_EQ(plugin.at("plugins/review/skills/review/SKILL.md"), ConfigType::Plugin);

    // ...but a plugin.json alone is something else, e.g. a Grafana plugin.
    const std::map<std::filesystem::path, ConfigType> grafana = classifyConfigs({
        "src/plugin.json",
        "src/module.ts",
    });
    EXPECT_TRUE(grafana.empty());
}

TEST(ConfigTypeTest, TestEachPluginManifestFindsItsPlugin) {
    const std::map<std::filesystem::path, ConfigType> configs = classifyConfigs({
        "codex/.codex-plugin/plugin.json",
        "codex/commands/a.md",
        "copilot/.github/plugin/plugin.json",
        "copilot/commands/a.md",
        "old-copilot/.plugin/plugin.json",
        "old-copilot/commands/a.md",
        "cursor/.cursor-plugin/plugin.json",
        "cursor/commands/a.md",
        "both/.claude-plugin/plugin.json",     // one plugin with two manifests
        "both/.codex-plugin/plugin.json",
        "both/commands/a.md",
    });

    EXPECT_EQ(configs.at("codex/commands/a.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("copilot/commands/a.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("old-copilot/commands/a.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("cursor/commands/a.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("both/commands/a.md"), ConfigType::Plugin);
    EXPECT_EQ(configs.size(), 11);   // every file above is part of a plugin
}

TEST(ConfigTypeTest, TestCodexAndCopilotPluginFiles) {
    const std::map<std::filesystem::path, ConfigType> configs = classifyConfigs({
        "plugin/.codex-plugin/plugin.json",
        "plugin/.github/plugin/plugin.json",
        "plugin/agents/reviewer.agent.md",
        "plugin/hooks.json",
        "plugin/mcp.json",
        "plugin/.github/mcp.json",
        "plugin/lsp.json",
        "plugin/.app.json",
        "plugin/SKILL.md",
        "plugin/com.github.copilot/rules/style.md",
        "plugin/assets/icon.png",
        "plugin/docs/hooks.json",
    });

    EXPECT_EQ(configs.at("plugin/.codex-plugin/plugin.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/.github/plugin/plugin.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/agents/reviewer.agent.md"), ConfigType::Plugin);  // Copilot
    EXPECT_EQ(configs.at("plugin/hooks.json"), ConfigType::Plugin);                // Copilot
    EXPECT_EQ(configs.at("plugin/mcp.json"), ConfigType::Plugin);                  // Agent Plugins
    EXPECT_EQ(configs.at("plugin/.github/mcp.json"), ConfigType::Plugin);          // not MCP
    EXPECT_EQ(configs.at("plugin/lsp.json"), ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/.app.json"), ConfigType::Plugin);                 // Codex
    EXPECT_EQ(configs.at("plugin/SKILL.md"), ConfigType::Plugin);                  // Copilot
    EXPECT_EQ(configs.at("plugin/com.github.copilot/rules/style.md"), ConfigType::Plugin);

    EXPECT_EQ(configs.count("plugin/assets/icon.png"), 0);
    EXPECT_EQ(configs.count("plugin/docs/hooks.json"), 0);
}

TEST(ConfigTypeTest, TestMarketplaceFiles) {
    EXPECT_EQ(classifyConfig(".agents/plugins/marketplace.json"), ConfigType::Plugin);      // Codex
    EXPECT_EQ(classifyConfig(".agents/plugins/api_marketplace.json"), ConfigType::Plugin);  // Codex
    EXPECT_EQ(classifyConfig(".github/plugin/marketplace.json"), ConfigType::Plugin);       // Copilot
    EXPECT_EQ(classifyConfig(".plugin/marketplace.json"), ConfigType::Plugin);              // Copilot
    EXPECT_EQ(classifyConfig(".cursor-plugin/marketplace.json"), ConfigType::Plugin);       // Cursor, Codex

    EXPECT_FALSE(classifyConfig("marketplace.json").has_value());   // too common a name on its own
}
