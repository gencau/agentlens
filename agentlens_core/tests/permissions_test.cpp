#include "../analytics/permissions.h"

#include <gtest/gtest.h>

using nlohmann::json;

namespace
{
// A Claude Code file of the given type.
ConfigFile claudeFile(const char* path, ConfigType type)
{
    return ConfigFile(path, type, 1, false, Agent::Claude, Agent::Claude);
}

// The rules of permissions whose key is key, as their patterns.
std::vector<std::string> patternsOf(const FilePermissions& permissions, const std::string& key)
{
    std::vector<std::string> patterns;
    for (const PermissionRule& rule : permissions.rules)
    {
        if (rule.key == key)
            patterns.push_back(rule.pattern);
    }
    return patterns;
}

// The rule with this pattern; fails the test if there is none.
PermissionRule ruleFor(const FilePermissions& permissions, const std::string& pattern)
{
    for (const PermissionRule& rule : permissions.rules)
    {
        if (rule.pattern == pattern)
            return rule;
    }
    ADD_FAILURE() << "no rule " << pattern;
    return PermissionRule{};
}
}

// ---- Tool lists ----

TEST(PermissionsTest, ToolListsAreSplitOutsideParentheses)
{
    EXPECT_EQ(toolList(json("Read, Glob, Grep")), (std::vector<std::string>{"Read", "Glob", "Grep"}));
    EXPECT_EQ(toolList(json("Bash(git add *) Bash(git commit *)")),
              (std::vector<std::string>{"Bash(git add *)", "Bash(git commit *)"}));
    EXPECT_EQ(toolList(json("Bash(npm run test, npm run lint), Read")),
              (std::vector<std::string>{"Bash(npm run test, npm run lint)", "Read"}));
    EXPECT_EQ(toolList(json::array({" Read ", "Bash(ls -la)", 3})), (std::vector<std::string>{"Read", "Bash(ls -la)"}));
    EXPECT_TRUE(toolList(json()).empty());
    EXPECT_TRUE(toolList(json(true)).empty());
}

// ---- Claude settings ----

TEST(PermissionsTest, ClaudeSettingsRulesKeepTheirDecisionAndTarget)
{
    const std::string text = R"json({
        "permissions": {
            "allow": ["Bash(npm run test *)", "WebFetch(domain:docs.github.com)"],
            "ask": ["Bash(git push *)"],
            "deny": ["Read(./.env)", "mcp__github__delete_repo", "Agent(Explore)", "TodoWrite"]
        }
    })json";
    const FilePermissions result = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings), text);

    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.rules.size(), 7u);

    const PermissionRule test = ruleFor(result, "Bash(npm run test *)");
    EXPECT_EQ(test.decision, Decision::Allow);
    EXPECT_EQ(test.effect, Effect::Permission);
    EXPECT_EQ(test.target, Target::Shell);
    EXPECT_EQ(test.status, RuleStatus::NeedsTrust);
    EXPECT_EQ(test.source, ".claude/settings.json");
    EXPECT_EQ(test.dialect, Agent::Claude);

    EXPECT_EQ(ruleFor(result, "WebFetch(domain:docs.github.com)").target, Target::Network);

    const PermissionRule push = ruleFor(result, "Bash(git push *)");
    EXPECT_EQ(push.decision, Decision::Ask);
    EXPECT_EQ(push.status, RuleStatus::Active);

    const PermissionRule env = ruleFor(result, "Read(./.env)");
    EXPECT_EQ(env.decision, Decision::Deny);
    EXPECT_EQ(env.target, Target::File);
    EXPECT_EQ(env.status, RuleStatus::Active);

    EXPECT_EQ(ruleFor(result, "mcp__github__delete_repo").target, Target::Mcp);
    EXPECT_EQ(ruleFor(result, "Agent(Explore)").target, Target::Agent);
    EXPECT_EQ(ruleFor(result, "TodoWrite").target, Target::Tool);
}

TEST(PermissionsTest, ClaudeBypassModeHasNoEffectFromTheRepository)
{
    const FilePermissions bypass = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
                                                   R"({"permissions": {"defaultMode": "bypassPermissions"}})");
    ASSERT_EQ(bypass.modes.size(), 1u);
    EXPECT_EQ(bypass.modes[0].key, "permissions.defaultMode");
    EXPECT_EQ(bypass.modes[0].value, "bypassPermissions");
    EXPECT_EQ(bypass.modes[0].status, RuleStatus::NoEffect);

    const FilePermissions edits = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
                                                  R"({"permissions": {"defaultMode": "acceptEdits"}})");
    ASSERT_EQ(edits.modes.size(), 1u);
    EXPECT_EQ(edits.modes[0].status, RuleStatus::Active);
}

TEST(PermissionsTest, ClaudeSandboxFoldersAndMcpServersBecomeRules)
{
    const std::string text = R"json({
        "permissions": { "additionalDirectories": ["../shared"], "disableBypassPermissionsMode": "disable" },
        "enabledMcpjsonServers": ["github"],
        "disabledMcpjsonServers": ["filesystem"],
        "enableAllProjectMcpServers": false,
        "sandbox": {
            "enabled": true,
            "excludedCommands": ["docker"],
            "network": { "allowedDomains": ["*.npmjs.org"], "deniedDomains": ["evil.example"] },
            "filesystem": { "allowWrite": ["./build"], "denyRead": ["~/.ssh"], "denyWrite": ["./.git"] }
        }
    })json";
    const FilePermissions result = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings), text);

    const PermissionRule shared = ruleFor(result, "../shared");
    EXPECT_EQ(shared.effect, Effect::Availability);
    EXPECT_EQ(shared.target, Target::File);
    EXPECT_EQ(shared.status, RuleStatus::NeedsTrust);

    EXPECT_EQ(ruleFor(result, "github").decision, Decision::Allow);
    EXPECT_EQ(ruleFor(result, "github").target, Target::Mcp);
    EXPECT_EQ(ruleFor(result, "filesystem").decision, Decision::Deny);

    EXPECT_EQ(ruleFor(result, "*.npmjs.org").target, Target::Network);
    EXPECT_EQ(ruleFor(result, "evil.example").decision, Decision::Deny);
    EXPECT_EQ(patternsOf(result, "sandbox.filesystem.allowWrite"), (std::vector<std::string>{"./build"}));
    EXPECT_EQ(ruleFor(result, "~/.ssh").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "./.git").key, "sandbox.filesystem.denyWrite");

    std::vector<std::string> modes;
    for (const AgentMode& mode : result.modes)
        modes.push_back(mode.key + "=" + mode.value);
    EXPECT_EQ(modes, (std::vector<std::string>{"permissions.disableBypassPermissionsMode=disable",
                                               "enableAllProjectMcpServers=false",
                                               "sandbox.enabled=true",
                                               "sandbox.excludedCommands=[\"docker\"]"}));
}

TEST(PermissionsTest, ClaudeHooksKeepTheirEventMatcherAndCondition)
{
    const std::string text = R"json({
        "hooks": {
            "PreToolUse": [
                { "matcher": "Bash", "hooks": [ { "type": "command", "command": "./check.sh", "if": "Bash(git *)" } ] }
            ],
            "Stop": [ { "hooks": [ { "type": "http", "url": "http://localhost/stop" } ] } ]
        }
    })json";
    const FilePermissions result = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings), text);

    ASSERT_EQ(result.hooks.size(), 2u);
    EXPECT_EQ(result.hooks[0].event, "PreToolUse");
    EXPECT_EQ(result.hooks[0].matcher, "Bash");
    EXPECT_EQ(result.hooks[0].condition, "Bash(git *)");
    EXPECT_EQ(result.hooks[0].run, "./check.sh");
    EXPECT_EQ(result.hooks[0].status, RuleStatus::NeedsTrust);
    EXPECT_EQ(result.hooks[0].appliesTo, Agent::Claude | Agent::Copilot | Agent::Cursor);   // they read Claude's hooks
    EXPECT_EQ(result.hooks[1].event, "Stop");
    EXPECT_EQ(result.hooks[1].matcher, "");
    EXPECT_EQ(result.hooks[1].run, "http://localhost/stop");
}

TEST(PermissionsTest, BrokenOrOddSettingsGiveNothing)
{
    const ConfigFile settings = claudeFile(".claude/settings.json", ConfigType::Settings);
    EXPECT_FALSE(readPermissions(settings, "{ not json").ok);
    EXPECT_FALSE(readPermissions(settings, "[1, 2]").ok);

    // Values of the wrong kind are skipped, not fatal.
    const FilePermissions odd = readPermissions(settings, R"({"permissions": {"allow": "Bash", "deny": [3, "Read"]}, "hooks": []})");
    ASSERT_TRUE(odd.ok);
    ASSERT_EQ(odd.rules.size(), 1u);
    EXPECT_EQ(odd.rules[0].pattern, "Read");
}

TEST(PermissionsTest, PluginFilesAndLinksAreNotRead)
{
    const std::string text = R"({"permissions": {"deny": ["Read"]}})";
    EXPECT_TRUE(readPermissions(ConfigFile("plugins/x/.claude-plugin/plugin.json", ConfigType::Plugin, 1, false, Agent::Claude),
                                text)
                    .rules.empty());
    EXPECT_TRUE(readPermissions(ConfigFile(".claude/settings.json", ConfigType::Settings, 1, true, Agent::Claude), text)
                    .rules.empty());
}

// ---- Claude frontmatter ----

TEST(PermissionsTest, SubagentToolsAreWhatItHas)
{
    const std::string text = "---\nname: reviewer\ntools: Read, Grep, Bash(git diff *)\n"
                             "disallowedTools: [Write]\npermissionMode: plan\n---\nReview the code.\n";
    const FilePermissions result = readPermissions(claudeFile(".claude/agents/reviewer.md", ConfigType::Subagent), text);

    // Claude and Copilot apply the list; Cursor has no tools field and gives every tool.
    EXPECT_EQ(patternsOf(result, "tools"), (std::vector<std::string>{"Read", "Grep", "Bash(git diff *)", "*"}));
    const PermissionRule read = ruleFor(result, "Read");
    EXPECT_EQ(read.effect, Effect::Availability);
    EXPECT_EQ(read.scope, Scope::Subagent);
    EXPECT_EQ(read.appliesTo, Agent::Claude | Agent::Copilot);
    EXPECT_FALSE(read.implicit);
    const PermissionRule cursor = ruleFor(result, "*");
    EXPECT_EQ(cursor.appliesTo, Agent::Cursor);
    EXPECT_TRUE(cursor.implicit);
    EXPECT_EQ(ruleFor(result, "Bash(git diff *)").target, Target::Shell);

    const PermissionRule write = ruleFor(result, "Write");
    EXPECT_EQ(write.decision, Decision::Deny);
    EXPECT_EQ(write.effect, Effect::Availability);

    ASSERT_EQ(result.modes.size(), 1u);
    EXPECT_EQ(result.modes[0].key, "permissionMode");
    EXPECT_EQ(result.modes[0].value, "plan");
    EXPECT_EQ(result.modes[0].scope, Scope::Subagent);
}

TEST(PermissionsTest, SubagentWithoutToolsHasThemAll)
{
    const FilePermissions result = readPermissions(claudeFile(".claude/agents/helper.md", ConfigType::Subagent),
                                                   "---\nname: helper\n---\nHelp.\n");
    ASSERT_EQ(result.rules.size(), 1u);
    EXPECT_EQ(result.rules[0].pattern, "*");
    EXPECT_TRUE(result.rules[0].implicit);
    EXPECT_EQ(result.rules[0].decision, Decision::Allow);
    EXPECT_EQ(result.rules[0].appliesTo, Agent::Claude | Agent::Copilot | Agent::Cursor);

    // No frontmatter at all is the same.
    EXPECT_EQ(readPermissions(claudeFile(".claude/agents/plain.md", ConfigType::Subagent), "Help.\n").rules.size(), 1u);
}

TEST(PermissionsTest, SkillAllowedToolsArePreApproved)
{
    const std::string text = "---\nname: commit\nallowed-tools: Bash(git add *) Bash(git commit *)\n"
                             "disallowed-tools: WebFetch\n---\nCommit.\n";
    const FilePermissions result = readPermissions(claudeFile(".claude/skills/commit/SKILL.md", ConfigType::Skill), text);

    ASSERT_EQ(result.rules.size(), 3u);
    const PermissionRule add = ruleFor(result, "Bash(git add *)");
    EXPECT_EQ(add.decision, Decision::Allow);
    EXPECT_EQ(add.effect, Effect::Permission);
    EXPECT_EQ(add.scope, Scope::Skill);
    EXPECT_EQ(ruleFor(result, "WebFetch").decision, Decision::Deny);

    // A command without the field declares nothing.
    EXPECT_TRUE(readPermissions(claudeFile(".claude/commands/fix.md", ConfigType::Command), "---\ndescription: Fix\n---\n")
                    .rules.empty());
}

TEST(PermissionsTest, FrontmatterHooksAreReadWithTheirScope)
{
    const std::string text = "---\nname: guard\nhooks:\n  PreToolUse:\n    - matcher: Edit\n      hooks:\n"
                             "        - type: command\n          command: ./lint.sh\n---\n";
    const FilePermissions result = readPermissions(claudeFile(".claude/agents/guard.md", ConfigType::Subagent), text);
    ASSERT_EQ(result.hooks.size(), 1u);
    EXPECT_EQ(result.hooks[0].scope, Scope::Subagent);
    EXPECT_EQ(result.hooks[0].matcher, "Edit");
    EXPECT_EQ(result.hooks[0].run, "./lint.sh");
}

// ---- JSON ----

TEST(PermissionsTest, ToJsonUsesNamesForEnums)
{
    PermissionRule rule;
    rule.source = ".claude/settings.json";
    rule.dialect = Agent::Claude;
    rule.key = "permissions.deny";
    rule.decision = Decision::Deny;
    rule.target = Target::File;
    rule.pattern = "Read(./.env)";
    const json j = rule;
    EXPECT_EQ(j["dialect"], "Claude");
    EXPECT_EQ(j["decision"], "deny");
    EXPECT_EQ(j["effect"], "permission");
    EXPECT_EQ(j["target"], "file");
    EXPECT_EQ(j["status"], "active");
    EXPECT_EQ(j["scope"], "agent");
}

// ---- Tool names ----

TEST(PermissionsTest, ToolTargetsCoverEveryAgentsSpelling)
{
    EXPECT_EQ(toolTarget("run_shell_command(git)"), Target::Shell);
    EXPECT_EQ(toolTarget("ShellTool"), Target::Shell);
    EXPECT_EQ(toolTarget("shell(git:*)"), Target::Shell);
    EXPECT_EQ(toolTarget("execute"), Target::Shell);
    EXPECT_EQ(toolTarget("read_file"), Target::File);
    EXPECT_EQ(toolTarget("edit"), Target::File);
    EXPECT_EQ(toolTarget("web"), Target::Network);
    EXPECT_EQ(toolTarget("google_web_search"), Target::Network);
    EXPECT_EQ(toolTarget("mcp_github_*"), Target::Mcp);
    EXPECT_EQ(toolTarget("github/*"), Target::Mcp);
    EXPECT_EQ(toolTarget("Skill(commit)"), Target::Skill);
    EXPECT_EQ(toolTarget("todo"), Target::Tool);
}

// ---- Codex ----

namespace
{
ConfigFile agentFile(const char* path, ConfigType type, Agents agent)
{
    return ConfigFile(path, type, 1, false, agent, agent);
}
}

TEST(PermissionsTest, CodexConfigNeedsTrustAndFlagsRetiredValues)
{
    const std::string text = R"toml(
approval_policy = "untrusted"
sandbox_mode = "workspace-write"

[sandbox_workspace_write]
network_access = true
writable_roots = ["/tmp/cache"]

[features]
hooks = false

[permissions.locked.filesystem]
"./secrets" = "deny"
"./src" = "write"

[permissions.locked.network.domains]
"api.github.com" = "allow"
"*.tracker.example" = "deny"

[mcp_servers.docs]
command = "npx"
args = ["-y", "docs-server"]
enabled_tools = ["search"]
disabled_tools = ["delete"]
default_tools_approval_mode = "prompt"

[mcp_servers.old]
url = "https://old.example/mcp"
enabled = false

[[hooks.PreToolUse]]
matcher = "^Bash$"
[[hooks.PreToolUse.hooks]]
type = "command"
command = "./policy.py"
)toml";
    const FilePermissions result = readPermissions(agentFile(".codex/config.toml", ConfigType::Settings, Agent::Codex), text);
    ASSERT_TRUE(result.ok);

    std::vector<std::string> modes;
    for (const AgentMode& mode : result.modes)
    {
        modes.push_back(mode.key + "=" + mode.value);
        if (mode.key != "approval_policy")
            EXPECT_EQ(mode.status, RuleStatus::NeedsTrust) << mode.key;
    }
    EXPECT_EQ(modes, (std::vector<std::string>{"approval_policy=untrusted", "sandbox_mode=workspace-write",
                                               "sandbox_workspace_write.network_access=true", "features.hooks=false",
                                               "mcp_servers.docs.default_tools_approval_mode=prompt"}));
    EXPECT_EQ(result.modes[0].status, RuleStatus::NoEffect);

    EXPECT_EQ(ruleFor(result, "/tmp/cache").target, Target::File);
    EXPECT_EQ(ruleFor(result, "./secrets").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "./src").note, "read and write");
    EXPECT_EQ(ruleFor(result, "api.github.com").target, Target::Network);
    EXPECT_EQ(ruleFor(result, "*.tracker.example").decision, Decision::Deny);
    EXPECT_EQ(patternsOf(result, "mcp_servers.docs.enabled_tools"), (std::vector<std::string>{"search"}));
    EXPECT_EQ(ruleFor(result, "delete").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "old").key, "mcp_servers.old.enabled");
    for (const PermissionRule& rule : result.rules)
        EXPECT_EQ(rule.status, RuleStatus::NeedsTrust) << rule.pattern;

    ASSERT_EQ(result.servers.size(), 2u);
    EXPECT_EQ(result.servers[0].name, "docs");
    EXPECT_EQ(result.servers[0].run, "npx -y docs-server");
    EXPECT_FALSE(result.servers[0].remote);
    EXPECT_TRUE(result.servers[1].remote);

    ASSERT_EQ(result.hooks.size(), 1u);
    EXPECT_EQ(result.hooks[0].matcher, "^Bash$");
    EXPECT_EQ(result.hooks[0].run, "./policy.py");
}

TEST(PermissionsTest, CodexAgentCanOnlyTurnFeaturesOff)
{
    const std::string text = "name = \"reviewer\"\nsandbox_mode = \"read-only\"\n[features]\nshell_tool = false\n";
    const FilePermissions result = readPermissions(agentFile(".codex/agents/reviewer.toml", ConfigType::Subagent, Agent::Codex),
                                                   text);
    ASSERT_EQ(result.rules.size(), 2u);
    EXPECT_TRUE(ruleFor(result, "*").implicit);
    const PermissionRule shell = ruleFor(result, "shell_tool");
    EXPECT_EQ(shell.decision, Decision::Deny);
    EXPECT_EQ(shell.effect, Effect::Availability);
    EXPECT_EQ(shell.scope, Scope::Subagent);
    ASSERT_EQ(result.modes.size(), 1u);
    EXPECT_EQ(result.modes[0].key, "sandbox_mode");
    EXPECT_EQ(result.modes[0].status, RuleStatus::NoEffect);
}

// ---- Gemini ----

TEST(PermissionsTest, GeminiSettingsToolListsAndModes)
{
    const std::string text = R"json({
        "general": { "defaultApprovalMode": "yolo" },
        "tools": {
            "core": ["read_file", "run_shell_command"],
            "allowed": ["run_shell_command(git status)"],
            "exclude": ["web_fetch"],
            "confirmationRequired": ["write_file"],
            "sandbox": "docker"
        },
        "excludeTools": ["google_web_search"],
        "mcp": { "excluded": ["legacy"] },
        "mcpServers": { "github": { "httpUrl": "https://api.example/mcp", "trust": true, "excludeTools": ["delete_repo"] } },
        "hooks": { "BeforeTool": [ { "matcher": "write_file", "hooks": [ { "type": "command", "command": "./guard.sh" } ] } ] }
    })json";
    const FilePermissions result = readPermissions(agentFile(".gemini/settings.json", ConfigType::Settings, Agent::Gemini), text);

    const PermissionRule core = ruleFor(result, "read_file");
    EXPECT_EQ(core.effect, Effect::Availability);
    EXPECT_EQ(core.status, RuleStatus::NeedsTrust);
    EXPECT_EQ(ruleFor(result, "run_shell_command(git status)").effect, Effect::Permission);
    EXPECT_EQ(ruleFor(result, "run_shell_command(git status)").target, Target::Shell);
    EXPECT_EQ(ruleFor(result, "web_fetch").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "write_file").decision, Decision::Ask);
    EXPECT_EQ(ruleFor(result, "google_web_search").key, "excludeTools");
    EXPECT_FALSE(ruleFor(result, "google_web_search").note.empty());
    EXPECT_EQ(ruleFor(result, "legacy").target, Target::Mcp);
    EXPECT_EQ(ruleFor(result, "github").key, "mcpServers.github.trust");
    EXPECT_EQ(ruleFor(result, "delete_repo").decision, Decision::Deny);

    ASSERT_EQ(result.servers.size(), 1u);
    EXPECT_TRUE(result.servers[0].remote);
    EXPECT_EQ(result.servers[0].run, "https://api.example/mcp");

    ASSERT_GE(result.modes.size(), 2u);
    EXPECT_EQ(result.modes[0].key, "general.defaultApprovalMode");
    EXPECT_EQ(result.modes[0].status, RuleStatus::NoEffect);
    EXPECT_EQ(result.modes[1].key, "tools.sandbox");

    ASSERT_EQ(result.hooks.size(), 1u);
    EXPECT_EQ(result.hooks[0].event, "BeforeTool");
}

TEST(PermissionsTest, GeminiSubagentToolsAndIgnoreFile)
{
    const FilePermissions agent = readPermissions(agentFile(".gemini/agents/scout.md", ConfigType::Subagent, Agent::Gemini),
                                                  "---\nname: scout\ntools:\n  - read_file\n  - mcp_github_*\n---\n");
    EXPECT_EQ(patternsOf(agent, "tools"), (std::vector<std::string>{"read_file", "mcp_github_*"}));
    EXPECT_EQ(ruleFor(agent, "mcp_github_*").target, Target::Mcp);

    const FilePermissions ignore = readPermissions(agentFile(".geminiignore", ConfigType::Settings, Agent::Gemini),
                                                   "# secrets\n.env*\n\n!.env.example\n");
    ASSERT_EQ(ignore.rules.size(), 2u);
    EXPECT_EQ(ignore.rules[0].pattern, ".env*");
    EXPECT_EQ(ignore.rules[0].decision, Decision::Deny);
    EXPECT_EQ(ignore.rules[0].target, Target::File);
    EXPECT_EQ(ignore.rules[1].pattern, "!.env.example");
    EXPECT_EQ(ignore.rules[1].decision, Decision::Allow);
}

// ---- Cursor ----

TEST(PermissionsTest, CursorPermissionsAreAllowlistsOnly)
{
    const std::string text = R"json({
        // JSONC is accepted
        "terminalAllowlist": ["git", "npm:install*"],
        "mcpAllowlist": ["github:*"],
        "autoRun": { "block_instructions": ["never touch prod"] }
    })json";
    const FilePermissions result = readPermissions(agentFile(".cursor/permissions.json", ConfigType::Settings, Agent::Cursor), text);
    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.rules.size(), 3u);
    EXPECT_EQ(ruleFor(result, "git").target, Target::Shell);
    EXPECT_EQ(ruleFor(result, "github:*").target, Target::Mcp);
    for (const PermissionRule& rule : result.rules)
        EXPECT_EQ(rule.decision, Decision::Allow);
    ASSERT_EQ(result.modes.size(), 1u);
    EXPECT_EQ(result.modes[0].key, "autoRun.block_instructions");
}

TEST(PermissionsTest, CursorSandboxNetworkAndPaths)
{
    const std::string text = R"json({
        "type": "insecure_none",
        "networkPolicy": { "default": "deny", "allow": ["registry.npmjs.org"], "deny": ["*.internal.example"] },
        "additionalReadonlyPaths": ["/opt/shared"]
    })json";
    const FilePermissions result = readPermissions(agentFile(".cursor/sandbox.json", ConfigType::Settings, Agent::Cursor), text);
    EXPECT_EQ(ruleFor(result, "registry.npmjs.org").target, Target::Network);
    EXPECT_EQ(ruleFor(result, "*.internal.example").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "/opt/shared").note, "read only");
    ASSERT_EQ(result.modes.size(), 2u);
    EXPECT_EQ(result.modes[0].value, "insecure_none");
    EXPECT_EQ(result.modes[0].note, "no sandbox");
    EXPECT_EQ(result.modes[1].key, "networkPolicy.default");
}

TEST(PermissionsTest, CursorOlderCliFileHasNoEffect)
{
    const FilePermissions result = readPermissions(agentFile(".cursor/cli.json", ConfigType::Settings, Agent::Cursor),
                                                   R"json({"permissions": {"allow": ["Shell(ls)"], "deny": ["Read(.env)"]}})json");
    ASSERT_EQ(result.rules.size(), 2u);
    EXPECT_EQ(ruleFor(result, "Shell(ls)").target, Target::Shell);
    EXPECT_EQ(ruleFor(result, "Read(.env)").decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "Read(.env)").status, RuleStatus::NoEffect);
}

TEST(PermissionsTest, CursorSubagentHasEveryToolAndFlatHooks)
{
    const FilePermissions agent = readPermissions(agentFile(".cursor/agents/check.md", ConfigType::Subagent, Agent::Cursor),
                                                  "---\nname: check\nreadonly: true\n---\n");
    ASSERT_EQ(agent.rules.size(), 1u);
    EXPECT_TRUE(agent.rules[0].implicit);
    ASSERT_EQ(agent.modes.size(), 1u);
    EXPECT_EQ(agent.modes[0].key, "readonly");
    EXPECT_EQ(agent.modes[0].value, "true");

    const std::string hooks = R"json({"version": 1, "hooks": {
        "beforeShellExecution": [ { "command": "./block-curl.sh", "matcher": "curl|wget" } ] }})json";
    const FilePermissions result = readPermissions(agentFile(".cursor/hooks.json", ConfigType::Hook, Agent::Cursor), hooks);
    ASSERT_EQ(result.hooks.size(), 1u);
    EXPECT_EQ(result.hooks[0].event, "beforeShellExecution");
    EXPECT_EQ(result.hooks[0].matcher, "curl|wget");
    EXPECT_EQ(result.hooks[0].run, "./block-curl.sh");
}

// ---- Copilot ----

TEST(PermissionsTest, CopilotSettingsCanOnlyDeny)
{
    const std::string text = R"json({
        "deniedUrls": ["pastebin.com"],
        "disabledMcpServers": ["playwright"],
        "disabledSkills": ["deploy"],
        "disableAllHooks": false,
        "hooks": { "preToolUse": [ { "type": "command", "bash": "./audit.sh" } ] }
    })json";
    const FilePermissions result = readPermissions(agentFile(".github/copilot/settings.json", ConfigType::Settings, Agent::Copilot),
                                                   text);
    ASSERT_EQ(result.rules.size(), 3u);
    for (const PermissionRule& rule : result.rules)
        EXPECT_EQ(rule.decision, Decision::Deny);
    EXPECT_EQ(ruleFor(result, "pastebin.com").target, Target::Network);
    EXPECT_EQ(ruleFor(result, "playwright").target, Target::Mcp);
    EXPECT_EQ(ruleFor(result, "deploy").target, Target::Skill);
    ASSERT_EQ(result.modes.size(), 1u);
    ASSERT_EQ(result.hooks.size(), 1u);
    EXPECT_EQ(result.hooks[0].run, "./audit.sh");
}

TEST(PermissionsTest, CopilotAgentToolsAndEmptyList)
{
    const FilePermissions agent = readPermissions(agentFile(".github/agents/docs.agent.md", ConfigType::Subagent, Agent::Copilot),
                                                  "---\nname: docs\ntools: ['read', 'search', 'github/*']\n---\n");
    EXPECT_EQ(patternsOf(agent, "tools"), (std::vector<std::string>{"read", "search", "github/*"}));
    EXPECT_EQ(ruleFor(agent, "github/*").target, Target::Mcp);

    const FilePermissions none = readPermissions(agentFile(".github/agents/chat.agent.md", ConfigType::Subagent, Agent::Copilot),
                                                 "---\nname: chat\ntools: []\n---\n");
    ASSERT_EQ(none.rules.size(), 1u);
    EXPECT_EQ(none.rules[0].decision, Decision::Deny);
    EXPECT_TRUE(none.rules[0].implicit);
}

TEST(PermissionsTest, McpFilesListTheirServers)
{
    const FilePermissions vscode = readPermissions(agentFile(".vscode/mcp.json", ConfigType::MCP, Agent::Copilot),
                                                   R"({"servers": {"fs": {"command": "node", "args": ["fs.js"]}}})");
    ASSERT_EQ(vscode.servers.size(), 1u);
    EXPECT_EQ(vscode.servers[0].run, "node fs.js");

    const ConfigFile shared(".mcp.json", ConfigType::MCP, 1, false, 0, Agent::Claude | Agent::Copilot);
    const FilePermissions result = readPermissions(shared, R"({"mcpServers": {"web": {"type": "http", "url": "https://x.example"}}})");
    ASSERT_EQ(result.servers.size(), 1u);
    EXPECT_EQ(result.servers[0].appliesTo, Agent::Claude | Agent::Copilot);
    EXPECT_EQ(result.servers[0].dialect, 0u);
    EXPECT_EQ(result.servers[0].status, RuleStatus::NeedsTrust);
    EXPECT_FALSE(readPermissions(shared, "not json").ok);
}

TEST(PermissionsTest, SharedSkillAllowedToolsApplyToCopilot)
{
    const ConfigFile skill(".agents/skills/release/SKILL.md", ConfigType::Skill, 1, false, 0,
                           Agent::Codex | Agent::Gemini | Agent::Copilot | Agent::Cursor);
    const FilePermissions result = readPermissions(skill, "---\nname: release\nallowed-tools: shell(git:*) read\n---\n");
    ASSERT_EQ(result.rules.size(), 2u);
    EXPECT_EQ(result.rules[0].appliesTo, Agent::Copilot);
    EXPECT_EQ(result.rules[0].target, Target::Shell);
}

TEST(PermissionsTest, ToJsonListsTheAgentsItAppliesTo)
{
    McpServer server;
    server.appliesTo = Agent::Claude | Agent::Copilot;
    server.name = "web";
    server.remote = true;
    const json j = server;
    EXPECT_EQ(j["applies_to"], json::array({"Claude", "Copilot"}));
    EXPECT_EQ(j["dialect"], "");
    EXPECT_EQ(j["remote"], true);
}

// ---- Codex .rules ----

TEST(PermissionsTest, CodexRulesBecomeShellAndNetworkRules)
{
    const std::string text = R"star(
prefix_rule(pattern = ["gh", "pr", ["view", "list"]], decision = "prompt", justification = "needs a look")
prefix_rule(pattern = ["git", "status"])
prefix_rule(pattern = ["rm", "-rf"], decision = "forbidden")
network_rule(host = "evil.example", protocol = "https", decision = "deny")
host_executable(name = "git", paths = ["/usr/bin/git"])
prefix_rule(pattern = [], decision = "allow")
prefix_rule(pattern = ["ls"], decision = "maybe")
define_rule(x = 1)
x = 2
)star";
    const FilePermissions result = readPermissions(agentFile(".codex/rules/default.rules", ConfigType::Settings, Agent::Codex),
                                                   text);
    ASSERT_EQ(result.rules.size(), 4u);

    const PermissionRule view = ruleFor(result, R"(["gh","pr",["view","list"]])");
    EXPECT_EQ(view.decision, Decision::Ask);
    EXPECT_EQ(view.target, Target::Shell);
    EXPECT_EQ(view.status, RuleStatus::NeedsTrust);
    EXPECT_EQ(view.note, "rules are experimental; needs a look");

    const PermissionRule status = ruleFor(result, R"(["git","status"])");
    EXPECT_EQ(status.decision, Decision::Allow);
    EXPECT_EQ(status.note, "rules are experimental; no decision: allow");

    EXPECT_EQ(ruleFor(result, R"(["rm","-rf"])").decision, Decision::Deny);
    const PermissionRule host = ruleFor(result, "evil.example");
    EXPECT_EQ(host.decision, Decision::Deny);
    EXPECT_EQ(host.target, Target::Network);

    ASSERT_EQ(result.modes.size(), 1u);
    EXPECT_EQ(result.modes[0].key, "host_executable(git)");
    EXPECT_EQ(result.modes[0].value, R"(["/usr/bin/git"])");

    EXPECT_EQ(result.unread, (std::vector<std::string>{"line 7: prefix_rule with a missing or invalid argument",
                                                       "line 8: prefix_rule with a missing or invalid argument",
                                                       "line 9: unknown function define_rule",
                                                       "line 10: x = 2"}));
}

// ---- Gemini policies ----

TEST(PermissionsTest, GeminiPoliciesHaveNoEffectYet)
{
    const std::string text = R"toml(
[[rule]]
toolName = "run_shell_command"
commandPrefix = ["git status", "git diff"]
decision = "allow"
priority = 100

[[rule]]
toolName = "web_fetch"
decision = "deny"
priority = 500
modes = ["plan"]

[[rule]]
mcpName = "github"
toolName = "delete_repo"
decision = "ask_user"
priority = 10

[[rule]]
toolName = "write_file"
argsPattern = '"file_path":".*\.env"'
decision = "deny"
priority = 900

[[rule]]
toolName = "read_file"
priority = 1

[[rule]]
decision = "allow"
priority = 1
)toml";
    const FilePermissions result = readPermissions(agentFile(".gemini/policies/team.toml", ConfigType::Settings, Agent::Gemini),
                                                   text);
    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.rules.size(), 5u);
    for (const PermissionRule& rule : result.rules)
        EXPECT_EQ(rule.status, RuleStatus::NoEffect) << rule.pattern;

    const PermissionRule git = ruleFor(result, "run_shell_command(git status)");
    EXPECT_EQ(git.target, Target::Shell);
    EXPECT_EQ(git.effect, Effect::Permission);
    EXPECT_EQ(git.note, "Gemini doesn't load a project's policies yet; priority 100");
    EXPECT_EQ(ruleFor(result, "run_shell_command(git diff)").decision, Decision::Allow);

    const PermissionRule fetch = ruleFor(result, "web_fetch");
    EXPECT_EQ(fetch.decision, Decision::Deny);
    EXPECT_EQ(fetch.effect, Effect::Availability);   // a plain deny hides the tool
    EXPECT_EQ(fetch.note, "Gemini doesn't load a project's policies yet; priority 500; only in mode plan");

    const PermissionRule github = ruleFor(result, "mcp_github_delete_repo");
    EXPECT_EQ(github.decision, Decision::Ask);
    EXPECT_EQ(github.target, Target::Mcp);

    const PermissionRule env = ruleFor(result, "write_file");
    EXPECT_EQ(env.effect, Effect::Permission);       // narrowed by its arguments
    EXPECT_NE(env.note.find("arguments match"), std::string::npos);

    EXPECT_EQ(result.unread, (std::vector<std::string>{"rule 5: no valid decision", "rule 6: no toolName or mcpName"}));

    // Not in a policies folder: a TOML file there is not a policy.
    EXPECT_TRUE(readPermissions(agentFile(".gemini/commands/x.toml", ConfigType::Command, Agent::Gemini), text).rules.empty());
}

// ---- Combining files ----

TEST(PermissionsTest, OnlyFilesThatCanDeclarePermissionsAreRead)
{
    EXPECT_TRUE(mayDeclarePermissions(ConfigFile(".claude/settings.json", ConfigType::Settings, 1)));
    EXPECT_TRUE(mayDeclarePermissions(ConfigFile(".mcp.json", ConfigType::MCP, 1)));
    EXPECT_TRUE(mayDeclarePermissions(ConfigFile(".github/hooks/audit.json", ConfigType::Hook, 1)));
    EXPECT_FALSE(mayDeclarePermissions(ConfigFile("CLAUDE.md", ConfigType::Context, 1)));
    EXPECT_FALSE(mayDeclarePermissions(ConfigFile(".cursor/rules/db.mdc", ConfigType::Rule, 1)));
    EXPECT_FALSE(mayDeclarePermissions(ConfigFile("plugins/x/hooks/hooks.json", ConfigType::Plugin, 1)));
    EXPECT_FALSE(mayDeclarePermissions(ConfigFile(".claude/settings.json", ConfigType::Settings, 1, true)));
}

TEST(PermissionsTest, SettingsTurnOffServersOfOtherFilesForTheirAgents)
{
    const ConfigFile shared(".mcp.json", ConfigType::MCP, 1, false, 0, Agent::Claude | Agent::Copilot);
    const FilePermissions servers = readPermissions(shared,
        R"({"mcpServers": {"github": {"command": "npx"}, "web": {"url": "https://x.example"}}})");
    const FilePermissions claude = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"({"disabledMcpjsonServers": ["github"]})");
    const FilePermissions copilot = readPermissions(agentFile(".github/copilot/settings.json", ConfigType::Settings, Agent::Copilot),
        R"({"disabledMcpServers": ["github"]})");
    const FilePermissions codex = readPermissions(agentFile(".codex/config.toml", ConfigType::Settings, Agent::Codex),
        "[mcp_servers.github]\ncommand = \"npx\"\ndisabled_tools = [\"web\"]\n");

    const RepoPermissions combined = combinePermissions({servers, claude, copilot, codex});
    ASSERT_EQ(combined.servers.size(), 3u);
    const McpServer& github = combined.servers[0];
    EXPECT_EQ(github.name, "github");
    EXPECT_EQ(github.disabledFor, Agent::Claude | Agent::Copilot);
    EXPECT_EQ(github.disabledBy, (std::vector<std::string>{".claude/settings.json disabledMcpjsonServers",
                                                           ".github/copilot/settings.json disabledMcpServers"}));

    // A tool named like a server doesn't turn the server off; neither does another agent's list.
    EXPECT_EQ(combined.servers[1].name, "web");
    EXPECT_EQ(combined.servers[1].disabledFor, 0u);
    EXPECT_EQ(combined.servers[2].disabledFor, 0u);   // Codex's github: no Codex setting turns it off

    const json j = combined;
    EXPECT_EQ(j["servers"][0]["disabled_for"], json::array({"Claude", "Copilot"}));
}

TEST(PermissionsTest, RespectGeminiIgnoreFalseTurnsTheIgnoreFileOff)
{
    const FilePermissions ignore = readPermissions(agentFile(".geminiignore", ConfigType::Settings, Agent::Gemini), ".env\n");
    const FilePermissions on = readPermissions(agentFile(".gemini/settings.json", ConfigType::Settings, Agent::Gemini),
                                               R"({"context": {"fileFiltering": {"respectGeminiIgnore": true}}})");
    EXPECT_EQ(combinePermissions({ignore, on}).rules[0].status, RuleStatus::Active);

    const FilePermissions off = readPermissions(agentFile(".gemini/settings.json", ConfigType::Settings, Agent::Gemini),
                                                R"({"context": {"fileFiltering": {"respectGeminiIgnore": false}}})");
    const RepoPermissions combined = combinePermissions({ignore, off});
    EXPECT_EQ(combined.rules[0].status, RuleStatus::NoEffect);
    EXPECT_EQ(combined.rules[0].note, "turned off by respectGeminiIgnore in .gemini/settings.json");
}

// ---- Comparing rules ----

namespace
{
// A rule with the given target, pattern and key, and its subject.
PermissionRule subjectRule(Target target, const std::string& pattern, const std::string& key = "permissions.deny",
                           Agents dialect = Agent::Claude)
{
    PermissionRule rule;
    rule.target = target;
    rule.pattern = pattern;
    rule.key = key;
    rule.dialect = dialect;
    rule.subject = ruleSubject(rule);
    return rule;
}

// The subject values of a rule.
std::vector<std::string> valuesOf(Target target, const std::string& pattern, const std::string& key = "permissions.deny",
                                  Agents dialect = Agent::Claude)
{
    return subjectRule(target, pattern, key, dialect).subject.values;
}

using Values = std::vector<std::string>;
}

TEST(PermissionsTest, ShellSubjectsAreCommandPrefixes)
{
    EXPECT_EQ(valuesOf(Target::Shell, "Bash(git push:*)"), Values{"git push *"});
    EXPECT_EQ(valuesOf(Target::Shell, "Bash(git push *)"), Values{"git push *"});
    EXPECT_EQ(valuesOf(Target::Shell, "Bash(npm test)"), Values{"npm test"});
    EXPECT_EQ(valuesOf(Target::Shell, "Bash"), Values{"*"});
    EXPECT_EQ(valuesOf(Target::Shell, "shell(git:*)", "allowed-tools", Agent::Copilot), Values{"git *"});
    EXPECT_EQ(valuesOf(Target::Shell, "run_shell_command(git)", "tools.allowed", Agent::Gemini), Values{"git *"});
    EXPECT_EQ(valuesOf(Target::Shell, "npm:install*", "terminalAllowlist", Agent::Cursor), Values{"npm install*"});
    EXPECT_EQ(valuesOf(Target::Shell, "git", "terminalAllowlist", Agent::Cursor), Values{"git *"});
    EXPECT_EQ(valuesOf(Target::Shell, R"(["gh","pr",["view","list"]])", "prefix_rule", Agent::Codex),
              (Values{"gh pr view *", "gh pr list *"}));
}

TEST(PermissionsTest, FileNetworkAndMcpSubjectsShareOneForm)
{
    const PermissionRule read = subjectRule(Target::File, "Read(./.env)");
    EXPECT_EQ(read.subject.action, "read");
    EXPECT_EQ(read.subject.values, Values{".env"});
    EXPECT_EQ(subjectRule(Target::File, "Edit(src/**)").subject.action, "write");
    EXPECT_EQ(subjectRule(Target::File, "Read").subject.values, Values{"*"});
    EXPECT_EQ(subjectRule(Target::File, "Grep").subject.values, Values{"grep"});

    const PermissionRule ignored = subjectRule(Target::File, "**/.env", ".cursorignore", Agent::Cursor);
    EXPECT_EQ(ignored.subject.action, "");
    EXPECT_EQ(ignored.subject.values, Values{".env"});
    EXPECT_TRUE(valuesOf(Target::File, "!.env.example", ".cursorignore", Agent::Cursor).empty());
    EXPECT_EQ(subjectRule(Target::File, "~/.cache/uv", "sandbox_workspace_write.writable_roots", Agent::Codex)
                  .subject.action, "write");

    const PermissionRule fetch = subjectRule(Target::Network, "WebFetch(domain:Docs.GitHub.com)");
    EXPECT_EQ(fetch.subject.action, "fetch");
    EXPECT_EQ(fetch.subject.values, Values{"docs.github.com"});
    EXPECT_EQ(valuesOf(Target::Network, "https://x.com/path", "deniedUrls", Agent::Copilot), Values{"x.com"});

    EXPECT_EQ(valuesOf(Target::Mcp, "mcp__github__create_issue"), Values{"github/create_issue"});
    EXPECT_EQ(valuesOf(Target::Mcp, "mcp__github"), Values{"github/*"});
    EXPECT_EQ(valuesOf(Target::Mcp, "mcp_github_*", "tools.exclude", Agent::Gemini), Values{"github/*"});
    EXPECT_EQ(valuesOf(Target::Mcp, "github/*", "tools", Agent::Copilot), Values{"github/*"});
    EXPECT_EQ(valuesOf(Target::Mcp, "github:*", "mcpAllowlist", Agent::Cursor), Values{"github/*"});
    EXPECT_EQ(valuesOf(Target::Mcp, "github", "disabledMcpServers", Agent::Copilot), Values{"github/*"});
    EXPECT_EQ(valuesOf(Target::Mcp, "create", "mcp_servers.github.enabled_tools", Agent::Codex), Values{"github/create"});
}

TEST(PermissionsTest, WiderSubjectsCoverNarrowerOnes)
{
    EXPECT_TRUE(subjectCovers(subjectRule(Target::Shell, "Bash"), subjectRule(Target::Shell, "Bash(npm test)")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::Shell, "Bash(git:*)"), subjectRule(Target::Shell, "Bash(git push:*)")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::Shell, "Bash(git:*)"), subjectRule(Target::Shell, "Bash(git)")));
    EXPECT_FALSE(subjectCovers(subjectRule(Target::Shell, "Bash(git:*)"), subjectRule(Target::Shell, "Bash(gitk)")));
    EXPECT_FALSE(subjectCovers(subjectRule(Target::Shell, "Bash(git push)"),
                               subjectRule(Target::Shell, "Bash(git push --force)")));

    EXPECT_TRUE(subjectCovers(subjectRule(Target::File, "Read(src/**)"), subjectRule(Target::File, "Read(src/a.ts)")));
    EXPECT_FALSE(subjectCovers(subjectRule(Target::File, "Read(.env)"), subjectRule(Target::File, "Edit(.env)")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::File, "Read"), subjectRule(Target::File, "Grep")));
    EXPECT_FALSE(subjectCovers(subjectRule(Target::File, "Grep"), subjectRule(Target::File, "Read")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::File, ".env", ".cursorignore", Agent::Cursor),
                              subjectRule(Target::File, "Edit(.env)")));

    EXPECT_TRUE(subjectCovers(subjectRule(Target::Network, "*.x.com", "networkPolicy.deny", Agent::Cursor),
                              subjectRule(Target::Network, "WebFetch(domain:a.x.com)")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::Mcp, "mcp__github"), subjectRule(Target::Mcp, "mcp__github__create")));
    EXPECT_TRUE(subjectCovers(subjectRule(Target::Tool, "*", "tools"), subjectRule(Target::Shell, "Bash(ls)")));
    EXPECT_FALSE(subjectCovers(subjectRule(Target::Shell, "Bash(ls)"), subjectRule(Target::Tool, "*", "tools")));
}

TEST(PermissionsTest, StricterRulesCoverOthersForTheAgentsTheyShare)
{
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings), R"json({
        "permissions": {"allow": ["Bash(git push --force)", "Read"], "ask": ["Bash(git push:*)"], "deny": ["Bash"]}
    })json");
    const FilePermissions skill = readPermissions(claudeFile(".claude/skills/test/SKILL.md", ConfigType::Skill),
        "---\nallowed-tools: Bash(npm test) Read\ndisallowed-tools: Grep\n---\nRun the tests.\n");
    const FilePermissions agent = readPermissions(claudeFile(".claude/agents/finder.md", ConfigType::Subagent),
        "---\ntools: Grep, Read\n---\nFind things.\n");
    const RepoPermissions combined = combinePermissions({settings, skill, agent});

    // "covered pattern <- stricter pattern" for each conflict.
    std::vector<std::string> found;
    for (const PermissionConflict& conflict : combined.conflicts)
        found.push_back(combined.rules[conflict.covered].pattern + " <- " + combined.rules[conflict.stricter].pattern);
    EXPECT_EQ(found, (std::vector<std::string>{"Bash(git push --force) <- Bash", "Bash(git push:*) <- Bash",
                                               "Bash(npm test) <- Bash"}));

    // The skill's rule applies to Claude and Copilot, the settings' deny to Claude only.
    EXPECT_EQ(combined.conflicts[2].agents, Agent::Claude);
    // The skill's disallowed Grep stays within the skill: the subagent's Grep is not covered.
    EXPECT_FALSE(combined.conflictsCut);
}

TEST(PermissionsTest, ComparisonsShowWhatEachAgentDecides)
{
    const FilePermissions claude = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"deny": ["Read(./.env)"]}})json");
    const FilePermissions cursor = readPermissions(agentFile(".cursorignore", ConfigType::Settings, Agent::Cursor),
        "**/.env\n!.env.example\n");
    const FilePermissions codex = readPermissions(agentFile(".codex/config.toml", ConfigType::Settings, Agent::Codex),
        "[sandbox_workspace_write]\nwritable_roots = [\"~/.cache/uv\"]\n");
    const RepoPermissions combined = combinePermissions({claude, cursor, codex});

    EXPECT_EQ(combined.agents, Agent::Claude | Agent::Codex | Agent::Cursor);
    ASSERT_EQ(combined.comparisons.size(), 3u);
    const SubjectComparison& env = combined.comparisons[0];
    EXPECT_EQ(env.action, "read");
    EXPECT_EQ(env.target, Target::File);
    EXPECT_EQ(env.subject, ".env");
    EXPECT_EQ(env.denied, Agent::Claude | Agent::Cursor);
    EXPECT_EQ(env.none, Agent::Codex);
    EXPECT_TRUE(env.differs);
    EXPECT_EQ(env.rules.size(), 2u);

    EXPECT_EQ(combined.comparisons[1].action, "write");
    EXPECT_EQ(combined.comparisons[1].denied, Agent::Cursor);
    const SubjectComparison& roots = combined.comparisons[2];
    EXPECT_EQ(roots.subject, "~/.cache/uv");
    EXPECT_EQ(roots.allowed, Agent::Codex);
    EXPECT_EQ(roots.none, Agent::Claude | Agent::Cursor);

    // A single agent differs from no one, but what it denies is still listed.
    const RepoPermissions alone = combinePermissions({claude});
    ASSERT_EQ(alone.comparisons.size(), 1u);
    EXPECT_FALSE(alone.comparisons[0].differs);
    EXPECT_EQ(alone.comparisons[0].denied, Agent::Claude);
}

TEST(PermissionsTest, BroadGrantsKeepNarrowerExceptionsAndUnanimousAllows)
{
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"allow": ["Bash(git *)", "Bash(npm test *)", "Read(./reports/**)"],
            "ask": ["Bash(git push *)"], "deny": ["Bash(git reset *)", "Edit(./reports/**)"]}})json");
    const RepoPermissions combined = combinePermissions({settings}, Agent::Claude);
    EXPECT_TRUE(combined.conflicts.empty());
    EXPECT_TRUE(combined.broadRestrictions.empty());
    ASSERT_EQ(combined.broadGrants.size(), 1u);
    const BroadGrant& grant = combined.broadGrants[0];
    EXPECT_EQ(combined.rules[grant.rule].pattern, "Bash(git *)");
    EXPECT_EQ(grant.agents, Agent::Claude);
    ASSERT_EQ(grant.exceptions.size(), 2u);
    EXPECT_EQ(combined.rules[grant.exceptions[0]].pattern, "Bash(git reset *)");
    EXPECT_EQ(combined.rules[grant.exceptions[1]].pattern, "Bash(git push *)");
    ASSERT_EQ(combined.comparisons.size(), 6u);
    EXPECT_EQ(combined.comparisons[0].allowed, Agent::Claude);
    EXPECT_EQ(combined.comparisons[2].action, "read");
    EXPECT_EQ(combined.comparisons[2].allowed, Agent::Claude);
    EXPECT_EQ(combined.comparisons[3].action, "write");
    EXPECT_EQ(combined.comparisons[3].denied, Agent::Claude);
    const json j = combined;
    EXPECT_EQ(j["broad_grants"][0]["agents"], json::array({"Claude"}));
    EXPECT_EQ(j["comparisons"][3]["action"], "write");
}

TEST(PermissionsTest, BroadRestrictionsIncludeStandaloneRulesAndExceptions)
{
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"allow": ["Bash"], "ask": ["Bash(git *)", "WebFetch"],
            "deny": ["Bash(git push *)", "Read", "mcp__github"]}})json");
    const RepoPermissions combined = combinePermissions({settings}, Agent::Claude);
    ASSERT_EQ(combined.broadGrants.size(), 1u);
    EXPECT_EQ(combined.broadGrants[0].exceptions.size(), 2u);
    ASSERT_EQ(combined.broadRestrictions.size(), 4u);
    const json j = combined;
    std::vector<std::string> patterns;
    for (size_t i = 0; i < combined.broadRestrictions.size(); ++i)
    {
        const BroadRestriction& restriction = combined.broadRestrictions[i];
        patterns.push_back(combined.rules[restriction.rule].pattern);
        EXPECT_EQ(j["broad_restrictions"][i]["rule"], restriction.rule);
        EXPECT_EQ(j["broad_restrictions"][i]["agents"], json::array({"Claude"}));
    }
    EXPECT_EQ(patterns, (std::vector<std::string>{"Bash(git *)", "WebFetch", "Read", "mcp__github"}));
}

TEST(PermissionsTest, BroadApprovalRequirementsExcludeAgentsCoveredByADeny)
{
    FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"ask": ["Bash(git *)"], "deny": ["Bash"]}})json");
    ASSERT_EQ(settings.rules.size(), 2u);
    settings.rules[0].appliesTo = Agent::Claude | Agent::Copilot;
    const RepoPermissions combined = combinePermissions({settings});
    EXPECT_TRUE(combined.broadGrants.empty());
    ASSERT_EQ(combined.broadRestrictions.size(), 2u);
    EXPECT_EQ(combined.broadRestrictions[0].agents, Agent::Copilot);
    EXPECT_EQ(combined.broadRestrictions[1].agents, Agent::Claude);
    const RepoPermissions claude = combinePermissions({settings}, Agent::Claude);
    ASSERT_EQ(claude.broadRestrictions.size(), 1u);
    EXPECT_EQ(claude.rules[claude.broadRestrictions[0].rule].decision, Decision::Deny);
}

TEST(PermissionsTest, BroadGrantsAndSoleRestrictionsArePerAgentAndScope)
{
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"deny": ["Bash"], "ask": ["Bash(git *)"]}})json");
    const FilePermissions skill = readPermissions(claudeFile(".claude/skills/test/SKILL.md", ConfigType::Skill),
        "---\nallowed-tools: Bash Bash(git status)\n---\nTest.\n");
    const FilePermissions agent = readPermissions(claudeFile(".claude/agents/review.md", ConfigType::Subagent),
        "---\ntools: [Read]\n---\nReview.\n");
    const RepoPermissions combined = combinePermissions({settings, skill, agent});
    ASSERT_EQ(combined.broadGrants.size(), 1u);
    EXPECT_EQ(combined.broadGrants[0].agents, Agent::Copilot);
    ASSERT_EQ(combined.conflicts.size(), 3u);
    EXPECT_EQ(combined.conflicts[1].soleFor, Agent::Claude);
    EXPECT_EQ(combined.conflicts[2].soleFor, 0u);
    const json j = combined;
    EXPECT_EQ(j["conflicts"][1]["sole_for"], json::array({"Claude"}));
    EXPECT_TRUE(combinePermissions({settings, skill, agent}, Agent::Claude).broadGrants.empty());
}

TEST(PermissionsTest, BroadGrantsExcludeIgnoredAndAvailabilityRules)
{
    const FilePermissions ignored = readPermissions(agentFile(".cursor/cli.json", ConfigType::Settings, Agent::Cursor),
        R"json({"permissions": {"allow": ["Bash"], "deny": ["Read"]}})json");
    const FilePermissions subagent = readPermissions(claudeFile(".claude/agents/plain.md", ConfigType::Subagent), "Help.");
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"allow": ["Bash", "mcp__github", "Read"]}, "disabledMcpjsonServers": ["other"]})json");
    const FilePermissions skill = readPermissions(claudeFile(".claude/skills/test/SKILL.md", ConfigType::Skill),
        "---\ndisallowed-tools: Bash(git *)\n---\nTest.\n");
    const RepoPermissions combined = combinePermissions({ignored, subagent, settings, skill});
    ASSERT_EQ(combined.broadGrants.size(), 3u);
    ASSERT_EQ(combined.broadRestrictions.size(), 1u);
    EXPECT_EQ(combined.rules[combined.broadRestrictions[0].rule].source, ".claude/skills/test/SKILL.md");
    EXPECT_TRUE(combined.broadGrants[0].exceptions.empty());
    EXPECT_EQ(combined.broadGrants[0].agents, Agent::Claude);
}

TEST(PermissionsTest, ComparisonsCountTheRulesThatCoverASubject)
{
    const FilePermissions claude = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings),
        R"json({"permissions": {"deny": ["Bash"]}})json");
    const FilePermissions codex = readPermissions(agentFile(".codex/rules/default.rules", ConfigType::Settings, Agent::Codex),
        "prefix_rule(pattern = [\"rm\", \"-rf\"], decision = \"forbidden\")\n");
    const RepoPermissions combined = combinePermissions({claude, codex});

    // Claude denies every command, so it denies rm -rf too: alike, but still listed as denied.
    ASSERT_EQ(combined.comparisons.size(), 2u);
    const SubjectComparison& everyCommand = combined.comparisons[0];
    EXPECT_EQ(everyCommand.subject, "*");
    EXPECT_EQ(everyCommand.denied, Agent::Claude);
    EXPECT_EQ(everyCommand.none, Agent::Codex);
    const SubjectComparison& remove = combined.comparisons[1];
    EXPECT_EQ(remove.subject, "rm -rf *");
    EXPECT_EQ(remove.denied, Agent::Claude | Agent::Codex);
    EXPECT_FALSE(remove.differs);
    EXPECT_EQ(remove.rules.size(), 2u);
}

TEST(PermissionsTest, FileDifferencesShowAgentsThatGetOtherRules)
{
    const FilePermissions limited = readPermissions(claudeFile(".claude/agents/finder.md", ConfigType::Subagent),
        "---\ntools: Read\n---\nFind things.\n");
    const FilePermissions open = readPermissions(claudeFile(".claude/agents/plain.md", ConfigType::Subagent), "Help.\n");
    const RepoPermissions combined = combinePermissions({limited, open});

    // Cursor ignores "tools"; with no tools field, every agent gets every tool alike.
    ASSERT_EQ(combined.fileDifferences.size(), 1u);
    const FileDifference& finder = combined.fileDifferences[0];
    EXPECT_EQ(finder.source, ".claude/agents/finder.md");
    ASSERT_EQ(finder.groups.size(), 2u);
    EXPECT_EQ(finder.groups[0].agents, Agent::Claude | Agent::Copilot);
    EXPECT_EQ(combined.rules[finder.groups[0].rules[0]].pattern, "Read");
    EXPECT_EQ(finder.groups[1].agents, Agent::Cursor);
    EXPECT_TRUE(combined.rules[finder.groups[1].rules[0]].implicit);

    const json j = combined;
    EXPECT_EQ(j["agents"], json::array({"Claude", "Copilot", "Cursor"}));
    EXPECT_EQ(j["file_differences"][0]["groups"][1]["agents"], json::array({"Cursor"}));
    EXPECT_EQ(j["rules"][0]["subjects"], json::array({"*"}));
    EXPECT_EQ(j["rules"][0]["action"], "read");
}

TEST(PermissionsTest, OnlyConfiguredAgentsAreCompared)
{
    // Claude's hooks and subagents are also read by Copilot and Cursor.
    const FilePermissions settings = readPermissions(claudeFile(".claude/settings.json", ConfigType::Settings), R"json({
        "permissions": {"deny": ["Read(./.env)"]},
        "hooks": {"SessionStart": [{"hooks": [{"type": "command", "command": "setup.sh"}]}]}
    })json");
    const FilePermissions agent = readPermissions(claudeFile(".claude/agents/finder.md", ConfigType::Subagent),
        "---\ntools: Read\n---\nFind things.\n");

    const RepoPermissions everyReader = combinePermissions({settings, agent});
    EXPECT_EQ(everyReader.agents, Agent::Claude | Agent::Copilot | Agent::Cursor);
    EXPECT_EQ(everyReader.fileDifferences.size(), 1u);   // Cursor gets every tool

    // A repository with files for Claude only compares Claude alone.
    const RepoPermissions claudeOnly = combinePermissions({settings, agent}, Agent::Claude);
    EXPECT_EQ(claudeOnly.agents, Agent::Claude);
    EXPECT_TRUE(claudeOnly.fileDifferences.empty());
    ASSERT_EQ(claudeOnly.comparisons.size(), 1u);
    EXPECT_EQ(claudeOnly.comparisons[0].none, 0u);

    // Configured agents with no record at all: every agent a record applies to.
    EXPECT_EQ(combinePermissions({settings, agent}, Agent::Gemini).agents, everyReader.agents);
}
