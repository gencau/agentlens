#pragma once

#include "../agent_configs/config_files.h"

#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

// What configuration files say an agent may do, must ask about, or must not do, as
// declared in the repository (formats: methods/agent-permission-formats.md).

// The verdict of a rule. Each agent's words map to these: Codex "prompt" and Gemini
// "ask_user" are Ask, Codex "forbidden" is Deny.
enum class Decision { Allow, Ask, Deny };

// Permission: decides a call when it happens (run it without asking, ask, or refuse).
// Availability: decides which tools exist at all, e.g. a subagent's "tools" list.
enum class Effect { Permission, Availability };

// What a rule is about. Tool: a tool as a whole ("TodoWrite"), or one whose kind is unknown.
enum class Target { Tool, Shell, File, Mcp, Network, Agent, Skill };

// Whether a rule applies as found in the repository. NeedsTrust: only once the user
// trusts the folder. NoEffect: the agent ignores it in a project file.
enum class RuleStatus { Active, NeedsTrust, NoEffect };

// Where a rule applies: to the whole agent, or only while a subagent, skill or command runs.
enum class Scope { Agent, Subagent, Skill, Command };

std::string_view toString(Decision decision);
std::string_view toString(Effect effect);
std::string_view toString(Target target);
std::string_view toString(RuleStatus status);
std::string_view toString(Scope scope);

// One rule as written in a configuration file.
// ".claude/settings.json" {"permissions": {"deny": ["Read(./.env)"]}}
//     -> decision Deny, effect Permission, target File, key "permissions.deny", pattern "Read(./.env)"
struct PermissionRule
{
    std::string source;                     // the file it is in
    Agents dialect = 0;                     // whose syntax the pattern is in; 0 for a shared format
    Agents appliesTo = 0;                   // the agents that apply it
    Scope scope = Scope::Agent;
    std::string key;                        // the setting it comes from: "permissions.deny", "tools"
    Decision decision = Decision::Allow;
    Effect effect = Effect::Permission;
    Target target = Target::Tool;
    std::string pattern;                    // as written; "*" for every tool
    bool implicit = false;                  // not written: what a missing field means
    RuleStatus status = RuleStatus::Active;
    std::string note;                       // why NeedsTrust or NoEffect, or what it means
};

// A setting of the whole agent, or of a subagent: a permission mode, the sandbox.
// {"permissions": {"defaultMode": "acceptEdits"}} -> key "permissions.defaultMode", value "acceptEdits"
struct AgentMode
{
    std::string source;
    Agents dialect = 0;
    Agents appliesTo = 0;
    Scope scope = Scope::Agent;
    std::string key;
    std::string value;                      // as text: "acceptEdits", "true", "[\"docker\"]"
    RuleStatus status = RuleStatus::Active;
    std::string note;
};

// A hook that runs when the agent acts. What it allows or blocks is decided by its
// script, so only what it checks is known: the event, the tools it matches, and Claude's
// "if" rule.
struct HookCheck
{
    std::string source;
    Agents dialect = 0;
    Agents appliesTo = 0;
    Scope scope = Scope::Agent;
    std::string event;                      // "PreToolUse"
    std::string matcher;                    // the tools it runs for, "" for all
    std::string condition;                  // Claude's "if" rule ("Bash(git *)"), "" if none
    std::string run;                        // the command, URL or kind of handler
    RuleStatus status = RuleStatus::Active;
};

// An MCP server a file declares: each one adds tools to the agent.
// {"mcpServers": {"github": {"command": "npx", "args": ["-y", "server-github"]}}}
//     -> name "github", remote false, run "npx -y server-github"
struct McpServer
{
    std::string source;
    Agents dialect = 0;
    Agents appliesTo = 0;
    Scope scope = Scope::Agent;
    std::string name;
    bool remote = false;                    // reached by URL; false: a command run locally
    std::string run;                        // the command line or the URL
    RuleStatus status = RuleStatus::Active;
    std::string note;
    Agents disabledFor = 0;                 // the agents for which another file turns it off
    std::vector<std::string> disabledBy;    // those settings: ".claude/settings.json disabledMcpjsonServers"
};

// What one configuration file declares.
struct FilePermissions
{
    bool ok = true;                         // false if the file couldn't be parsed
    std::vector<PermissionRule> rules;
    std::vector<AgentMode> modes;
    std::vector<HookCheck> hooks;
    std::vector<McpServer> servers;
    std::vector<std::string> unread;        // what couldn't be read: "line 3: x = 1", "rule 2: no decision"
};

// Everything the files of a repository declare, together.
struct RepoPermissions
{
    std::vector<PermissionRule> rules;
    std::vector<AgentMode> modes;
    std::vector<HookCheck> hooks;
    std::vector<McpServer> servers;
};

// True for the files readPermissions may find something in: settings, subagents, skills,
// commands, hooks and MCP files, but not plugin files or symlinks.
bool mayDeclarePermissions(const ConfigFile& file);

// Reads what a configuration file declares, from its text: the settings, rules, policy,
// ignore, hook and MCP files of each agent, and the frontmatter of subagents, skills and
// commands. Plugin files give nothing.
FilePermissions readPermissions(const ConfigFile& file, const std::string& text);

// The records of every file, with what one file does to another's applied:
// - an MCP server turned off by a settings file (Claude's disabledMcpjsonServers, Copilot's
//   disabledMcpServers, Gemini's mcp.excluded, Codex's enabled = false) gets disabledFor
//   and disabledBy;
// - Gemini's "context.fileFiltering.respectGeminiIgnore": false makes .geminiignore's rules NoEffect.
RepoPermissions combinePermissions(const std::vector<FilePermissions>& files);

// The tools of a frontmatter list, written as a YAML list, with commas, or with spaces.
// Spaces and commas inside parentheses belong to the tool.
// "Read, Grep" -> {"Read", "Grep"}, "Bash(git add *) Bash(git commit *)" -> {"Bash(git add *)", "Bash(git commit *)"}
std::vector<std::string> toolList(const nlohmann::json& value);

// What a tool name in any agent's syntax is about.
// "Bash(npm test)", "run_shell_command(git)", "shell(git:*)" -> Shell; "Read(./.env)", "read_file" -> File;
// "WebFetch(domain:x.com)", "web" -> Network; "mcp__github__create_issue", "github/*" -> Mcp;
// "Task", "agent" -> Agent; "Skill(commit)" -> Skill; "TodoWrite" -> Tool
Target toolTarget(const std::string& pattern);

void to_json(nlohmann::json& j, const PermissionRule& rule);
void to_json(nlohmann::json& j, const AgentMode& mode);
void to_json(nlohmann::json& j, const HookCheck& hook);
void to_json(nlohmann::json& j, const McpServer& server);
void to_json(nlohmann::json& j, const FilePermissions& permissions);
void to_json(nlohmann::json& j, const RepoPermissions& permissions);
