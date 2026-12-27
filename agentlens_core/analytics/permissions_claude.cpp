#include "permission_readers.h"
#include "../../utils/string_utils.h"

using nlohmann::json;

// Claude Code: .claude/settings.json, .claude/settings.local.json, and the frontmatter of
// .claude/agents, .claude/skills and .claude/commands. Copilot and Cursor read some of
// these files too, which is why appliesTo varies by key.

static const char* const NEEDS_TRUST_NOTE = "applies once the user trusts the folder";

// The agents that run the hooks of .claude/settings*.json.
static const Agents SETTINGS_HOOK_AGENTS = Agent::Claude | Agent::Copilot | Agent::Cursor;

static FilePermissions readSettings(const std::string& source, const json& settings)
{
    FilePermissions result;
    const json permissions = valueAt(settings, "permissions");

    PermissionRule base;
    base.source = source;
    base.dialect = Agent::Claude;
    base.appliesTo = Agent::Claude;

    // Allow rules apply only in a trusted folder; ask and deny rules apply right away.
    PermissionRule allow = base;
    allow.key = "permissions.allow";
    allow.status = RuleStatus::NeedsTrust;
    allow.note = NEEDS_TRUST_NOTE;
    addRules(result, allow, stringsOf(valueAt(permissions, "allow")), true);

    PermissionRule ask = base;
    ask.key = "permissions.ask";
    ask.decision = Decision::Ask;
    addRules(result, ask, stringsOf(valueAt(permissions, "ask")), true);

    PermissionRule deny = base;
    deny.key = "permissions.deny";
    deny.decision = Decision::Deny;
    addRules(result, deny, stringsOf(valueAt(permissions, "deny")), true);

    // Folders outside the project the agent may work in.
    PermissionRule folders = base;
    folders.key = "permissions.additionalDirectories";
    folders.effect = Effect::Availability;
    folders.target = Target::File;
    folders.status = RuleStatus::NeedsTrust;
    folders.note = NEEDS_TRUST_NOTE;
    addRules(result, folders, stringsOf(valueAt(permissions, "additionalDirectories")), false);

    // MCP servers of .mcp.json allowed or refused.
    PermissionRule mcpOn = base;
    mcpOn.key = "enabledMcpjsonServers";
    mcpOn.effect = Effect::Availability;
    mcpOn.target = Target::Mcp;
    addRules(result, mcpOn, stringsOf(valueAt(settings, "enabledMcpjsonServers")), false);

    PermissionRule mcpOff = mcpOn;
    mcpOff.key = "disabledMcpjsonServers";
    mcpOff.decision = Decision::Deny;
    addRules(result, mcpOff, stringsOf(valueAt(settings, "disabledMcpjsonServers")), false);

    // The sandbox's network and file rules.
    PermissionRule domains = base;
    domains.target = Target::Network;
    domains.key = "sandbox.network.allowedDomains";
    addRules(result, domains, stringsOf(valueAt(settings, domains.key)), false);
    domains.key = "sandbox.network.deniedDomains";
    domains.decision = Decision::Deny;
    addRules(result, domains, stringsOf(valueAt(settings, domains.key)), false);

    PermissionRule paths = base;
    paths.target = Target::File;
    paths.key = "sandbox.filesystem.allowRead";
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);
    paths.key = "sandbox.filesystem.allowWrite";
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);
    paths.decision = Decision::Ask;
    paths.key = "sandbox.filesystem.ask";
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);
    paths.decision = Decision::Deny;
    paths.key = "sandbox.filesystem.denyRead";
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);
    paths.key = "sandbox.filesystem.denyWrite";
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);

    // Modes of the whole agent.
    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Claude;
    mode.appliesTo = Agent::Claude;
    const json defaultMode = valueAt(permissions, "defaultMode");
    if (!defaultMode.is_null())
    {
        AgentMode chosen = mode;
        chosen.key = "permissions.defaultMode";
        chosen.value = asText(defaultMode);
        // Claude Code ignores these two in project and local settings.
        if (chosen.value == "auto" || chosen.value == "bypassPermissions")
        {
            chosen.status = RuleStatus::NoEffect;
            chosen.note = "ignored in project and local settings";
        }
        result.modes.push_back(chosen);
    }
    addMode(result, mode, settings, "permissions.disableBypassPermissionsMode");
    addMode(result, mode, settings, "permissions.blockReadsOutsideWorkingDirectories");
    addMode(result, mode, settings, "permissions.blockWritesOutsideWorkingDirectories");
    addMode(result, mode, settings, "disableAutoMode");
    addMode(result, mode, settings, "enableAllProjectMcpServers");
    addMode(result, mode, settings, "sandbox.enabled");
    addMode(result, mode, settings, "sandbox.autoAllowBashIfSandboxed");
    addMode(result, mode, settings, "sandbox.allowUnsandboxedCommands");
    addMode(result, mode, settings, "sandbox.excludedCommands");

    // Copilot reads this one too.
    AgentMode hooksOff = mode;
    hooksOff.appliesTo = Agent::Claude | Agent::Copilot;
    addMode(result, hooksOff, settings, "disableAllHooks");

    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Claude;
    hook.appliesTo = SETTINGS_HOOK_AGENTS;
    hook.status = RuleStatus::NeedsTrust;
    addHooks(result, hook, valueAt(settings, "hooks"));
    return result;
}

static FilePermissions readSubagent(const std::string& source, const json& fields)
{
    FilePermissions result;
    PermissionRule base;
    base.source = source;
    base.dialect = Agent::Claude;
    base.scope = Scope::Subagent;

    // Copilot reads "tools" too; Cursor has no such field, so it gives the subagent every tool.
    PermissionRule tools = base;
    if (valueAt(fields, "tools").is_null())
    {
        tools.appliesTo = Agent::Claude | Agent::Copilot | Agent::Cursor;
        addSubagentTools(result, tools, nullptr, "no tools field: every tool of the main agent");
    }
    else
    {
        tools.appliesTo = Agent::Claude | Agent::Copilot;
        addSubagentTools(result, tools, valueAt(fields, "tools"), "");

        PermissionRule cursor = base;
        cursor.appliesTo = Agent::Cursor;
        cursor.key = "tools";
        cursor.effect = Effect::Availability;
        cursor.pattern = "*";
        cursor.implicit = true;
        cursor.note = "Cursor has no tools field: every tool of the main agent";
        result.rules.push_back(cursor);
    }

    PermissionRule removed = base;
    removed.appliesTo = Agent::Claude;
    removed.key = "disallowedTools";
    removed.decision = Decision::Deny;
    removed.effect = Effect::Availability;
    for (const std::string& pattern : toolList(valueAt(fields, "disallowedTools")))
    {
        PermissionRule rule = removed;
        rule.pattern = pattern;
        rule.target = toolTarget(pattern);
        if (contains(pattern, "("))
            rule.note = "removes the whole tool, not only what the parentheses name";
        result.rules.push_back(rule);
    }

    const json permissionMode = valueAt(fields, "permissionMode");
    if (!permissionMode.is_null())
    {
        AgentMode mode;
        mode.source = source;
        mode.dialect = Agent::Claude;
        mode.appliesTo = Agent::Claude;
        mode.scope = Scope::Subagent;
        mode.key = "permissionMode";
        mode.value = asText(permissionMode);
        mode.note = "ignored when the main agent runs in bypassPermissions, acceptEdits or auto mode";
        result.modes.push_back(mode);
    }
    return result;
}

// A skill's or command's "allowed-tools" are pre-approved while it runs; the other tools
// stay available under the usual permissions. Copilot CLI reads them too.
static FilePermissions readSkillOrCommand(const std::string& source, Scope scope, const json& fields)
{
    FilePermissions result;
    PermissionRule base;
    base.source = source;
    base.dialect = Agent::Claude;
    base.scope = scope;

    PermissionRule allowed = base;
    allowed.appliesTo = Agent::Claude | Agent::Copilot;
    allowed.key = "allowed-tools";
    allowed.note = "pre-approved while it runs; other tools stay available";
    addRules(result, allowed, toolList(valueAt(fields, "allowed-tools")), true);

    PermissionRule denied = base;
    denied.appliesTo = Agent::Claude;
    denied.key = "disallowed-tools";
    denied.decision = Decision::Deny;
    denied.note = "refused while it runs";
    addRules(result, denied, toolList(valueAt(fields, "disallowed-tools")), true);
    return result;
}

FilePermissions readClaudePermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const ConfigType type = file.getType();
    const std::string name = file.getFilename();
    const bool settings = type == ConfigType::Settings && (name == "settings.json" || name == "settings.local.json");
    const bool frontmatter = type == ConfigType::Subagent || type == ConfigType::Skill || type == ConfigType::Command;
    if (!settings && !frontmatter)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (settings)
        return readSettings(source, document);

    FilePermissions result;
    if (type == ConfigType::Subagent)
        result = readSubagent(source, document);
    else
        result = readSkillOrCommand(source, type == ConfigType::Skill ? Scope::Skill : Scope::Command, document);

    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Claude;
    hook.appliesTo = Agent::Claude;
    hook.scope = type == ConfigType::Subagent ? Scope::Subagent
               : type == ConfigType::Skill    ? Scope::Skill
                                              : Scope::Command;
    hook.status = RuleStatus::NeedsTrust;
    addHooks(result, hook, valueAt(document, "hooks"));
    return result;
}
