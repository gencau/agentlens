#include "../agent_configs/config_files.h"
#include "../agent_configs/config_types.h"
#include "../parsers/json_parser.h"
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

// CLAUDE.md as a link to AGENTS.md is a common way to keep one set of instructions.
TEST_F(TempDirectoryFixture, TestTraversalMarksSymlinks) {
    createFile("AGENTS.md");
    std::filesystem::create_symlink("AGENTS.md", tempDir / "CLAUDE.md");

    ConfigFileCollection configs = findConfigs(tempDir);
    ASSERT_EQ(configs.getConfigs().size(), 2);

    auto it = configs.getConfigs().find(ConfigFile("CLAUDE.md", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_TRUE(it->isSymlink());
    EXPECT_EQ(it->getSize(), std::string("AGENTS.md").size());   // like GitHub: the link's target path
    EXPECT_EQ(it->getSymlinkTarget(), "AGENTS.md");

    it = configs.getConfigs().find(ConfigFile("AGENTS.md", ConfigType::Context, 0));
    ASSERT_NE(it, configs.getConfigs().end());
    EXPECT_FALSE(it->isSymlink());
    EXPECT_EQ(it->getSize(), 1u);
}

TEST(TreeParserTest, ReadsSymlinksFromTheGitMode) {
    const nlohmann::json tree = nlohmann::json::parse(R"({"tree": [
        {"path": "AGENTS.md", "mode": "100644", "type": "blob", "size": 120, "sha": "a1b2"},
        {"path": "CLAUDE.md", "mode": "120000", "type": "blob", "size": 9, "sha": "c3d4"},
        {"path": "docs",      "mode": "040000", "type": "tree"}
    ]})");

    const std::vector<GitHubTreeFile> files = parseFilesFromJson(tree);
    ASSERT_EQ(files.size(), 2);   // folders are skipped
    EXPECT_EQ(files[0].path, "AGENTS.md");
    EXPECT_FALSE(files[0].isSymlink);
    EXPECT_EQ(files[1].path, "CLAUDE.md");
    EXPECT_TRUE(files[1].isSymlink);
    EXPECT_EQ(files[0].blobSha, "a1b2");
    EXPECT_EQ(files[1].blobSha, "c3d4");
}

TEST(ConfigFilesTest, SymlinkIsSavedAndReadBack) {
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 120));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 9, true));

    const nlohmann::json j = configs.getConfigs();   // uses to_json for each file
    std::optional<ConfigFileCollection> readBack = from_json(j);
    ASSERT_TRUE(readBack.has_value());

    auto it = readBack->getConfigs().find(ConfigFile("CLAUDE.md", ConfigType::Context, 0));
    ASSERT_NE(it, readBack->getConfigs().end());
    EXPECT_TRUE(it->isSymlink());
    it = readBack->getConfigs().find(ConfigFile("AGENTS.md", ConfigType::Context, 0));
    ASSERT_NE(it, readBack->getConfigs().end());
    EXPECT_FALSE(it->isSymlink());
}

TEST(ConfigFilesTest, AgentsAreSavedAndReadBack) {
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 9, false,
                                 Agent::Claude, Agent::Claude | Agent::Copilot));

    const nlohmann::json j = configs.getConfigs();
    EXPECT_EQ(j[0]["written_for"], nlohmann::json::parse(R"(["Claude"])"));
    EXPECT_EQ(j[0]["read_by"], nlohmann::json::parse(R"(["Claude", "Copilot"])"));

    std::optional<ConfigFileCollection> readBack = from_json(j);
    ASSERT_TRUE(readBack.has_value());
    EXPECT_EQ(readBack->getConfigs().begin()->getWrittenFor(), Agent::Claude);
    EXPECT_EQ(readBack->getConfigs().begin()->getReadBy(), Agent::Claude | Agent::Copilot);

    // Old snapshots have no agents; an unknown name means a corrupt file.
    const nlohmann::json old = nlohmann::json::parse(R"([{"path": "CLAUDE.md", "type": "Context", "size": 9}])");
    ASSERT_TRUE(from_json(old).has_value());
    EXPECT_EQ(from_json(old)->getConfigs().begin()->getReadBy(), 0u);
    const nlohmann::json bad = nlohmann::json::parse(R"([{"path": "CLAUDE.md", "type": "Context", "size": 9, "read_by": ["Clippy"]}])");
    EXPECT_FALSE(from_json(bad).has_value());
}

TEST(ConfigFilesTest, BlobShaIsSavedAndReadBack) {
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 120, false, 0, 0, "a1b2"));
    const nlohmann::json j = configs.getConfigs();
    EXPECT_EQ(j[0]["blob_sha"], "a1b2");

    std::optional<ConfigFileCollection> readBack = from_json(j);
    ASSERT_TRUE(readBack.has_value());
    EXPECT_EQ(readBack->getConfigs().begin()->getBlobSha(), "a1b2");

    const nlohmann::json old = nlohmann::json::parse(R"([{"path": "AGENTS.md", "type": "Context", "size": 9}])");
    EXPECT_EQ(from_json(old)->getConfigs().begin()->getBlobSha(), "");
}

TEST(ConfigFilesTest, SymlinkTargetIsSavedAndReadBack) {
    ConfigFile link("CLAUDE.md", ConfigType::Context, 9, true);
    link.setSymlinkTarget("AGENTS.md");
    ConfigFileCollection configs;
    configs.addConfig(link);
    const nlohmann::json j = configs.getConfigs();
    EXPECT_EQ(j[0]["symlink_target"], "AGENTS.md");

    std::optional<ConfigFileCollection> readBack = from_json(j);
    ASSERT_TRUE(readBack.has_value());
    EXPECT_EQ(readBack->getConfigs().begin()->getSymlinkTarget(), "AGENTS.md");

    const nlohmann::json old = nlohmann::json::parse(R"([{"path": "CLAUDE.md", "type": "Context", "size": 9, "symlink": true}])");
    EXPECT_EQ(from_json(old)->getConfigs().begin()->getSymlinkTarget(), "");
}

TEST(ConfigFilesTest, OldSnapshotsWithoutSymlinkReadAsFiles) {
    const nlohmann::json old = nlohmann::json::parse(R"([{"path": "CLAUDE.md", "type": "Context", "size": 9}])");
    std::optional<ConfigFileCollection> configs = from_json(old);
    ASSERT_TRUE(configs.has_value());
    EXPECT_FALSE(configs->getConfigs().begin()->isSymlink());

    const nlohmann::json bad = nlohmann::json::parse(R"([{"path": "CLAUDE.md", "type": "Context", "size": 9, "symlink": "yes"}])");
    EXPECT_FALSE(from_json(bad).has_value());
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
    EXPECT_EQ(classifyConfig(".geminiignore"), ConfigType::Settings);                      // Gemini ignore file
    EXPECT_EQ(classifyConfig("packages/web/.geminiignore"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".github/allowed_models.txt"), ConfigType::Settings);         // Copilot CLI models

    EXPECT_FALSE(classifyConfig("settings.json").has_value());                    // no agent folder
    EXPECT_FALSE(classifyConfig(".claude/my-settings.json").has_value());         // exact name only
    EXPECT_FALSE(classifyConfig(".claude/sub/settings.json").has_value());        // directly in .claude only
    EXPECT_FALSE(classifyConfig(".github/workflows/ci.yml").has_value());
    EXPECT_FALSE(classifyConfig("allowed_models.txt").has_value());              // only in .github
    EXPECT_FALSE(classifyConfig(".vscode/settings.json").has_value());           // mostly editor settings
    EXPECT_FALSE(classifyConfig(".grok/config.toml").has_value());               // Grok Build: not tracked yet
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
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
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

    EXPECT_EQ(configs.at("plugins/legal/.claude-plugin/plugin.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at(".claude-plugin/marketplace.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/commands/review.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/agents/contracts.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/skills/nda/SKILL.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/hooks/hooks.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugins/legal/.mcp.json").type, ConfigType::Plugin);  // not MCP

    // Not plugin files: outside the plugin, or not at the top of it.
    EXPECT_EQ(configs.count("plugins/legal/README.md"), 0);
    EXPECT_EQ(configs.count("plugins/legal/docs/commands/review.md"), 0);
    EXPECT_EQ(configs.count("plugins/other/commands/review.md"), 0);
    EXPECT_EQ(configs.count("commands/review.md"), 0);

    // The project's own configuration next to the plugin keeps its type.
    EXPECT_EQ(configs.at("CLAUDE.md").type, ConfigType::Context);
    EXPECT_EQ(configs.at(".claude/commands/review.md").type, ConfigType::Command);
}

TEST(ConfigTypeTest, TestGeminiExtensionAtRepositoryRoot) {
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
        "gemini-extension.json",
        "GEMINI.md",
        "commands/deploy/staging.toml",
        "src/GEMINI.md",
        ".gemini/commands/deploy.toml",
    });

    EXPECT_EQ(configs.at("gemini-extension.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("GEMINI.md").type, ConfigType::Plugin);            // not Context
    EXPECT_EQ(configs.at("commands/deploy/staging.toml").type, ConfigType::Plugin);

    // A GEMINI.md deeper in the repository is ordinary context.
    EXPECT_EQ(configs.at("src/GEMINI.md").type, ConfigType::Context);
    // The repository's own .gemini folder is not the extension's.
    EXPECT_EQ(configs.at(".gemini/commands/deploy.toml").type, ConfigType::Command);

    // Without the extension's manifest, its folders are ordinary folders.
    EXPECT_FALSE(classifyConfig("commands/deploy/staging.toml").has_value());
    EXPECT_EQ(classifyConfig("GEMINI.md"), ConfigType::Context);
}

TEST(ConfigTypeTest, TestPlainPluginJsonNeedsPluginFiles) {
    // Agent Plugins format: a plugin.json with a skill next to it is a plugin...
    const std::map<std::filesystem::path, ClassifiedConfig> plugin = classifyConfigs({
        "plugins/review/plugin.json",
        "plugins/review/skills/review/SKILL.md",
    });
    EXPECT_EQ(plugin.at("plugins/review/plugin.json").type, ConfigType::Plugin);
    EXPECT_EQ(plugin.at("plugins/review/skills/review/SKILL.md").type, ConfigType::Plugin);

    // ...but a plugin.json alone is something else, e.g. a Grafana plugin.
    const std::map<std::filesystem::path, ClassifiedConfig> grafana = classifyConfigs({
        "src/plugin.json",
        "src/module.ts",
    });
    EXPECT_TRUE(grafana.empty());
}

TEST(ConfigTypeTest, TestEachPluginManifestFindsItsPlugin) {
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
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

    EXPECT_EQ(configs.at("codex/commands/a.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("copilot/commands/a.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("old-copilot/commands/a.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("cursor/commands/a.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("both/commands/a.md").type, ConfigType::Plugin);
    EXPECT_EQ(configs.size(), 11);   // every file above is part of a plugin
}

TEST(ConfigTypeTest, TestCodexAndCopilotPluginFiles) {
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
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

    EXPECT_EQ(configs.at("plugin/.codex-plugin/plugin.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/.github/plugin/plugin.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/agents/reviewer.agent.md").type, ConfigType::Plugin);  // Copilot
    EXPECT_EQ(configs.at("plugin/hooks.json").type, ConfigType::Plugin);                // Copilot
    EXPECT_EQ(configs.at("plugin/mcp.json").type, ConfigType::Plugin);                  // Agent Plugins
    EXPECT_EQ(configs.at("plugin/.github/mcp.json").type, ConfigType::Plugin);          // not MCP
    EXPECT_EQ(configs.at("plugin/lsp.json").type, ConfigType::Plugin);
    EXPECT_EQ(configs.at("plugin/.app.json").type, ConfigType::Plugin);                 // Codex
    EXPECT_EQ(configs.at("plugin/SKILL.md").type, ConfigType::Plugin);                  // Copilot
    EXPECT_EQ(configs.at("plugin/com.github.copilot/rules/style.md").type, ConfigType::Plugin);

    EXPECT_EQ(configs.count("plugin/assets/icon.png"), 0);
    EXPECT_EQ(configs.count("plugin/docs/hooks.json"), 0);
}

TEST(ConfigTypeTest, TestAgentsOfEachFile) {
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
        "AGENTS.md",
        "CLAUDE.md",
        ".claude/commands/review.md",
        ".github/copilot-instructions.md",
        ".agents/skills/deploy/SKILL.md",
        ".codex/hooks.json",
        ".mcp.json",
        ".claude/settings.json",
    });

    // Open standards are written for no single agent.
    EXPECT_EQ(configs.at("AGENTS.md").writtenFor, 0u);
    EXPECT_EQ(configs.at("AGENTS.md").readBy, Agent::Codex | Agent::Copilot | Agent::Cursor);
    EXPECT_EQ(configs.at(".agents/skills/deploy/SKILL.md").writtenFor, 0u);
    EXPECT_EQ(configs.at(".agents/skills/deploy/SKILL.md").readBy,
              Agent::Codex | Agent::Gemini | Agent::Copilot | Agent::Cursor);
    // Neither is .mcp.json: Claude and Copilot CLI both read it, in the common "mcpServers" format.
    EXPECT_EQ(configs.at(".mcp.json").writtenFor, 0u);
    EXPECT_EQ(configs.at(".mcp.json").readBy, Agent::Claude | Agent::Copilot);

    // Claude's formats, which other agents also read.
    EXPECT_EQ(configs.at("CLAUDE.md").writtenFor, Agent::Claude);
    EXPECT_EQ(configs.at("CLAUDE.md").readBy, Agent::Claude | Agent::Copilot | Agent::Cursor);
    EXPECT_EQ(configs.at(".claude/commands/review.md").writtenFor, Agent::Claude);
    EXPECT_EQ(configs.at(".claude/commands/review.md").readBy, Agent::Claude | Agent::Copilot);
    // Claude's settings also hold hooks, which Copilot and Cursor run.
    EXPECT_EQ(configs.at(".claude/settings.json").readBy, Agent::Claude | Agent::Copilot | Agent::Cursor);

    EXPECT_EQ(configs.at(".github/copilot-instructions.md").writtenFor, Agent::Copilot);
    EXPECT_EQ(configs.at(".github/copilot-instructions.md").readBy, Agent::Copilot);
    EXPECT_EQ(configs.at(".codex/hooks.json").writtenFor, Agent::Codex);
}

TEST(ConfigTypeTest, TestPluginAgentsComeFromItsManifests) {
    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
        "both/.claude-plugin/plugin.json",
        "both/.codex-plugin/plugin.json",
        "both/commands/review.md",          // for Claude and Codex, from the two manifests
        "codex/.codex-plugin/plugin.json",
        "codex/commands/review.md",         // only Codex
        "standard/plugin.json",
        "standard/skills/review/SKILL.md",  // the open Agent Plugins format
        "extension/gemini-extension.json",
        "extension/GEMINI.md",              // only Gemini
    });

    EXPECT_EQ(configs.at("both/commands/review.md").writtenFor, Agent::Claude | Agent::Codex);
    EXPECT_EQ(configs.at("both/commands/review.md").readBy, Agent::Claude | Agent::Codex | Agent::Copilot);
    EXPECT_EQ(configs.at("codex/commands/review.md").writtenFor, Agent::Codex);
    EXPECT_EQ(configs.at("codex/commands/review.md").readBy, Agent::Codex);
    EXPECT_EQ(configs.at("standard/skills/review/SKILL.md").writtenFor, 0u);
    EXPECT_EQ(configs.at("standard/skills/review/SKILL.md").readBy, Agent::Codex | Agent::Copilot);
    EXPECT_EQ(configs.at("extension/GEMINI.md").writtenFor, Agent::Gemini);
}

TEST(ConfigTypeTest, TestAgentNames) {
    EXPECT_TRUE(agentNames(0).empty());
    // Always in the same order, whatever order the bits were combined in.
    const std::vector<std::string_view> expected = {"Claude", "Copilot", "Cursor"};
    EXPECT_EQ(agentNames(Agent::Cursor | Agent::Claude | Agent::Copilot), expected);

    EXPECT_EQ(agentFromString("Gemini"), Agent::Gemini);
    EXPECT_FALSE(agentFromString("gemini").has_value());   // names are exact
}

TEST(ConfigTypeTest, TestCursorFiles) {
    EXPECT_EQ(classifyConfig(".cursorrules"), ConfigType::Context);                    // older single file
    EXPECT_EQ(classifyConfig(".cursor/rules/react.mdc"), ConfigType::Rule);
    EXPECT_EQ(classifyConfig(".cursor/rules/frontend/components.mdc"), ConfigType::Rule);  // subfolders allowed
    EXPECT_EQ(classifyConfig("packages/web/.cursor/rules/api.mdc"), ConfigType::Rule);
    EXPECT_EQ(classifyConfig(".cursor/commands/release.md"), ConfigType::Command);
    EXPECT_EQ(classifyConfig(".cursor/agents/reviewer.md"), ConfigType::Subagent);
    EXPECT_EQ(classifyConfig(".cursor/skills/deploy/SKILL.md"), ConfigType::Skill);
    EXPECT_EQ(classifyConfig(".cursor/hooks.json"), ConfigType::Hook);
    EXPECT_EQ(classifyConfig(".cursor/mcp.json"), ConfigType::MCP);
    EXPECT_EQ(classifyConfig(".cursor/permissions.json"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".cursor/sandbox.json"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".cursor/environment.json"), ConfigType::Settings);
    EXPECT_EQ(classifyConfig(".cursorignore"), ConfigType::Settings);

    EXPECT_FALSE(classifyConfig(".cursor/rules/notes.md").has_value());     // only .mdc are rules
    EXPECT_FALSE(classifyConfig(".cursor/hooks/format.sh").has_value());    // a hook's script, not configuration

    const std::map<std::filesystem::path, ClassifiedConfig> configs = classifyConfigs({
        ".cursor/rules/react.mdc",
        ".claude/agents/reviewer.md",
    });
    EXPECT_EQ(configs.at(".cursor/rules/react.mdc").writtenFor, Agent::Cursor);
    EXPECT_EQ(configs.at(".cursor/rules/react.mdc").readBy, Agent::Cursor);
    // Cursor also loads Claude's subagents.
    EXPECT_EQ(configs.at(".claude/agents/reviewer.md").readBy, Agent::Claude | Agent::Copilot | Agent::Cursor);
}

TEST(ConfigTypeTest, TestMarketplaceFiles) {
    EXPECT_EQ(classifyConfig(".agents/plugins/marketplace.json"), ConfigType::Plugin);      // Codex
    EXPECT_EQ(classifyConfig(".agents/plugins/api_marketplace.json"), ConfigType::Plugin);  // Codex
    EXPECT_EQ(classifyConfig(".github/plugin/marketplace.json"), ConfigType::Plugin);       // Copilot
    EXPECT_EQ(classifyConfig(".plugin/marketplace.json"), ConfigType::Plugin);              // Copilot
    EXPECT_EQ(classifyConfig(".cursor-plugin/marketplace.json"), ConfigType::Plugin);       // Cursor, Codex

    EXPECT_FALSE(classifyConfig("marketplace.json").has_value());   // too common a name on its own
}
