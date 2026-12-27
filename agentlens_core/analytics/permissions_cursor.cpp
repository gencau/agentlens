#include "permission_readers.h"

using nlohmann::json;

// Cursor: .cursor/permissions.json, .cursor/sandbox.json, the older .cursor/cli.json,
// .cursorignore, .cursor/hooks.json, .cursor/mcp.json and the subagents of .cursor/agents.

static PermissionRule baseRule(const std::string& source)
{
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Cursor;
    rule.appliesTo = Agent::Cursor;
    return rule;
}

static AgentMode baseMode(const std::string& source)
{
    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Cursor;
    mode.appliesTo = Agent::Cursor;
    return mode;
}

// Allowlists only: the file has no ask or deny keys.
static FilePermissions readPermissionsFile(const std::string& source, const json& document)
{
    FilePermissions result;
    PermissionRule rule = baseRule(source);
    rule.note = "used in the Auto-review, Allowlist and Run Everything modes, instead of the IDE's list";
    rule.key = "terminalAllowlist";
    rule.target = Target::Shell;
    addRules(result, rule, stringsOf(valueAt(document, rule.key)), false);
    rule.key = "mcpAllowlist";
    rule.target = Target::Mcp;
    addRules(result, rule, stringsOf(valueAt(document, rule.key)), false);

    AgentMode advice = baseMode(source);
    advice.note = "advice to the auto-review classifier, not enforced";
    addMode(result, advice, document, "autoRun.allow_instructions");
    addMode(result, advice, document, "autoRun.block_instructions");
    return result;
}

static FilePermissions readSandbox(const std::string& source, const json& document)
{
    FilePermissions result;
    PermissionRule domain = baseRule(source);
    domain.target = Target::Network;
    domain.key = "networkPolicy.allow";
    addRules(result, domain, stringsOf(valueAt(document, domain.key)), false);
    domain.key = "networkPolicy.deny";
    domain.decision = Decision::Deny;
    addRules(result, domain, stringsOf(valueAt(document, domain.key)), false);

    PermissionRule path = baseRule(source);
    path.target = Target::File;
    path.key = "additionalReadwritePaths";
    path.note = "read and write";
    addRules(result, path, stringsOf(valueAt(document, path.key)), false);
    path.note = "read only";
    path.key = "additionalReadonlyPaths";
    addRules(result, path, stringsOf(valueAt(document, path.key)), false);
    path.key = "additionalReadPaths";
    addRules(result, path, stringsOf(valueAt(document, path.key)), false);

    AgentMode mode = baseMode(source);
    const json type = valueAt(document, "type");
    if (!type.is_null())
    {
        AgentMode chosen = mode;
        chosen.key = "type";
        chosen.value = asText(type);
        if (chosen.value == "insecure_none")
            chosen.note = "no sandbox";
        result.modes.push_back(chosen);
    }
    addMode(result, mode, document, "networkPolicy.default");
    addMode(result, mode, document, "readBoundary");
    addMode(result, mode, document, "disableTmpWrite");
    addMode(result, mode, document, "privateTmp");
    addMode(result, mode, document, "enableSharedBuildCache");
    return result;
}

// The older CLI's file: {"permissions": {"allow": ["Shell(ls)"], "deny": ["Read(.env)"]}}.
static FilePermissions readCli(const std::string& source, const json& document)
{
    FilePermissions result;
    PermissionRule rule = baseRule(source);
    rule.status = RuleStatus::NoEffect;
    rule.note = "older CLI file, no longer documented";
    rule.key = "permissions.allow";
    addRules(result, rule, stringsOf(valueAt(document, rule.key)), true);
    rule.key = "permissions.deny";
    rule.decision = Decision::Deny;
    addRules(result, rule, stringsOf(valueAt(document, rule.key)), true);
    return result;
}

// A subagent has every tool of the main agent; "readonly" only stops edits.
static FilePermissions readSubagent(const std::string& source, const json& fields)
{
    FilePermissions result;
    PermissionRule tools = baseRule(source);
    tools.scope = Scope::Subagent;
    addSubagentTools(result, tools, nullptr, "every tool of the main agent, MCP tools included");

    AgentMode mode = baseMode(source);
    mode.scope = Scope::Subagent;
    if (valueAt(fields, "readonly") == true)
        mode.note = "no file edits and no state-changing shell commands";
    addMode(result, mode, fields, "readonly");
    return result;
}

FilePermissions readCursorPermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const std::string name = file.getFilename();
    const ConfigType type = file.getType();

    if (name == ".cursorignore")
    {
        FilePermissions result;
        PermissionRule rule = baseRule(source);
        rule.key = ".cursorignore";
        rule.target = Target::File;
        rule.note = "the terminal and MCP tools can still read these files";
        addIgnoreLines(result, rule, text);
        return result;
    }

    const bool settings = type == ConfigType::Settings &&
                          (name == "permissions.json" || name == "sandbox.json" || name == "cli.json");
    const bool hooks = type == ConfigType::Hook;
    const bool mcp = type == ConfigType::MCP;
    const bool subagent = type == ConfigType::Subagent;
    if (!settings && !hooks && !mcp && !subagent)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (name == "permissions.json")
        return readPermissionsFile(source, document);
    if (name == "sandbox.json")
        return readSandbox(source, document);
    if (name == "cli.json")
        return readCli(source, document);
    if (subagent)
        return readSubagent(source, document);

    FilePermissions result;
    if (hooks)
    {
        HookCheck hook;
        hook.source = source;
        hook.dialect = Agent::Cursor;
        hook.appliesTo = Agent::Cursor;
        hook.status = RuleStatus::NeedsTrust;
        addHooks(result, hook, valueAt(document, "hooks"));
    }
    else
    {
        McpServer server;
        server.source = source;
        server.dialect = Agent::Cursor;
        server.appliesTo = Agent::Cursor;
        addMcpServers(result, server, valueAt(document, "mcpServers"));
    }
    return result;
}
