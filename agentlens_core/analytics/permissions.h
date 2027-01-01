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

// A rule's pattern in one form for every agent, so that rules of different agents can be compared.
// Claude "Bash(git push:*)", Codex ["git","push"], Cursor "git push" -> values {"git push *"}
// Claude "Read(./.env)", .cursorignore ".env" -> values {".env"}, action "read" and ""
struct RuleSubject
{
    std::string action;                     // File: "read" or "write"; Network: "fetch" or "search"; "" for any
    std::vector<std::string> values;        // empty if the pattern can't be compared
};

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
    RuleSubject subject;                    // set by combinePermissions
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

// A rule that never applies, for some agents, because a stricter rule covers it.
// "permissions.deny" "Bash" and a skill's "allowed-tools" "Bash(npm test)" -> the skill's rule is covered
struct PermissionConflict
{
    size_t stricter = 0;                    // index in RepoPermissions::rules
    size_t covered = 0;                     // index in RepoPermissions::rules
    Agents agents = 0;                      // the agents for which the covered rule doesn't apply
    Agents soleFor = 0;                     // no other restriction fully covers this rule for these agents
};

// An explicit broad permission and the narrower restrictions inside it.
struct BroadGrant
{
    size_t rule = 0;
    Agents agents = 0;                      // agents for which the grant isn't fully overridden
    std::vector<size_t> exceptions;          // rule indexes, each with its own appliesTo
};

// An explicit broad deny or approval requirement.
struct BroadRestriction
{
    size_t rule = 0;
    Agents agents = 0;                      // agents for which the restriction applies
};

// What each of the repository's agents decides about one subject, from the whole-agent rules
// written for it and those that cover it.
// .cursorignore ".env" in a repository read by Claude and Cursor -> denied Cursor, none Claude
struct SubjectComparison
{
    Target target = Target::Tool;
    std::string subject;                    // one of the rules' subject values
    std::string action;                     // read/write or fetch/search when distinguished
    Agents denied = 0;
    Agents asked = 0;
    Agents allowed = 0;
    Agents none = 0;                        // the repository's agents with no such rule
    bool differs = false;                   // true if the agents don't all decide alike
    std::vector<size_t> rules;              // indexes in RepoPermissions::rules
};

// Agents that get the same rules from a file.
struct AgentGroup
{
    Agents agents = 0;
    std::vector<size_t> rules;              // indexes in RepoPermissions::rules
};

// A subagent, skill or command file that gives its agents different rules.
// ".claude/agents/x.md" tools Read -> Claude and Copilot {Read}, Cursor {every tool}
struct FileDifference
{
    std::string source;
    std::vector<AgentGroup> groups;         // two or more
};

// Everything the files of a repository declare, together, and how the rules compare.
struct RepoPermissions
{
    std::vector<PermissionRule> rules;
    std::vector<AgentMode> modes;
    std::vector<HookCheck> hooks;
    std::vector<McpServer> servers;
    Agents agents = 0;                      // the agents compared: see combinePermissions
    std::vector<PermissionConflict> conflicts;
    bool conflictsCut = false;              // true if there were more than MAX_CONFLICTS
    std::vector<BroadGrant> broadGrants;
    std::vector<BroadRestriction> broadRestrictions;
    std::vector<SubjectComparison> comparisons;
    std::vector<FileDifference> fileDifferences;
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
// Then each rule gets its subject, and the rules are compared (conflicts, comparisons).
// configured: the agents the repository has files of its own for (written_for). Only they
// are compared, so that Claude's hooks, which Copilot and Cursor also read, don't add
// those agents to a Claude-only repository. 0, or none of them with a record: every agent
// a record applies to.
RepoPermissions combinePermissions(const std::vector<FilePermissions>& files, Agents configured = 0);

// The most conflicts combinePermissions lists.
constexpr size_t MAX_CONFLICTS = 500;
// The most subject values of one rule: a Codex rule with more alternatives isn't compared.
constexpr size_t MAX_SUBJECT_VALUES = 32;

// The subject of a rule, from its target, pattern, key and dialect.
// "Bash(git push:*)" -> {"", {"git push *"}}; "WebFetch(domain:x.com)" -> {"fetch", {"x.com"}};
// "mcp__github__create_issue" -> {"", {"github/create_issue"}}; an ignore file's "!x" -> no values
RuleSubject ruleSubject(const PermissionRule& rule);

// True if the rule wider applies to everything covered does: same target (or wider is every
// tool), a matching action, and each value of covered matched by a value of wider.
// "Bash" covers "Bash(npm test)"; "git *" covers "git push *"; "src/**" covers "src/a.ts"
bool subjectCovers(const PermissionRule& wider, const PermissionRule& covered);

// The conflicts, comparisons and file differences of the rules, for the agents chosen as in
// combinePermissions; rules must have their subjects.
void compareRules(RepoPermissions& combined, Agents configured);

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
void to_json(nlohmann::json& j, const PermissionConflict& conflict);
void to_json(nlohmann::json& j, const BroadGrant& grant);
void to_json(nlohmann::json& j, const BroadRestriction& restriction);
void to_json(nlohmann::json& j, const SubjectComparison& comparison);
void to_json(nlohmann::json& j, const AgentGroup& group);
void to_json(nlohmann::json& j, const FileDifference& difference);
void to_json(nlohmann::json& j, const RepoPermissions& permissions);
