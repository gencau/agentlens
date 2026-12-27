#include "permission_readers.h"

using nlohmann::json;

// GitHub Copilot: .github/copilot/settings*.json, .github/hooks/*.json, the custom agents
// of .github/agents (and the older .github/chatmodes), the prompt files of .github/prompts,
// the skills of .github/skills, and .github/mcp.json and .vscode/mcp.json.

static PermissionRule baseRule(const std::string& source)
{
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Copilot;
    rule.appliesTo = Agent::Copilot;
    return rule;
}

static HookCheck baseHook(const std::string& source)
{
    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Copilot;
    hook.appliesTo = Agent::Copilot;
    hook.status = RuleStatus::NeedsTrust;
    return hook;
}

// A repository may only add to these lists; allow lists, the sandbox and the permission
// mode can't be set from it.
static FilePermissions readSettings(const std::string& source, const json& settings)
{
    FilePermissions result;
    PermissionRule rule = baseRule(source);
    rule.decision = Decision::Deny;
    rule.key = "deniedUrls";
    rule.target = Target::Network;
    addRules(result, rule, stringsOf(valueAt(settings, rule.key)), false);

    rule.effect = Effect::Availability;
    rule.key = "disabledMcpServers";
    rule.target = Target::Mcp;
    addRules(result, rule, stringsOf(valueAt(settings, rule.key)), false);
    rule.key = "disabledSkills";
    rule.target = Target::Skill;
    addRules(result, rule, stringsOf(valueAt(settings, rule.key)), false);

    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Copilot;
    mode.appliesTo = Agent::Copilot;
    addMode(result, mode, settings, "disableAllHooks");
    addMode(result, mode, settings, "respectGitignore");

    addHooks(result, baseHook(source), valueAt(settings, "hooks"));
    return result;
}

static FilePermissions readAgent(const std::string& source, const json& fields)
{
    FilePermissions result;
    PermissionRule tools = baseRule(source);
    tools.scope = Scope::Subagent;
    addSubagentTools(result, tools, valueAt(fields, "tools"), "no tools field: every tool");

    McpServer server;
    server.source = source;
    server.dialect = Agent::Copilot;
    server.appliesTo = Agent::Copilot;
    server.scope = Scope::Subagent;
    server.note = "not used in VS Code";
    addMcpServers(result, server, valueAt(fields, "mcp-servers"));

    HookCheck hook = baseHook(source);
    hook.scope = Scope::Subagent;
    addHooks(result, hook, valueAt(fields, "hooks"));
    return result;
}

FilePermissions readCopilotPermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const std::string name = file.getFilename();
    const ConfigType type = file.getType();
    const bool settings = type == ConfigType::Settings && (name == "settings.json" || name == "settings.local.json");
    const bool known = settings || type == ConfigType::Hook || type == ConfigType::Subagent ||
                       type == ConfigType::Command || type == ConfigType::Skill || type == ConfigType::MCP;
    if (!known)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (settings)
        return readSettings(source, document);
    if (type == ConfigType::Subagent)
        return readAgent(source, document);

    FilePermissions result;
    if (type == ConfigType::Hook)
        addHooks(result, baseHook(source), valueAt(document, "hooks"));
    else if (type == ConfigType::Command)
    {
        // A prompt file's tools replace the agent's while it runs; without them, the agent's apply.
        PermissionRule tools = baseRule(source);
        tools.scope = Scope::Command;
        tools.key = "tools";
        tools.effect = Effect::Availability;
        tools.note = "prompt files run only in VS Code's Local mode, which is deprecated";
        addRules(result, tools, toolList(valueAt(document, "tools")), true);
    }
    else if (type == ConfigType::Skill)
    {
        PermissionRule allowed = baseRule(source);
        allowed.scope = Scope::Skill;
        allowed.key = "allowed-tools";
        allowed.note = "pre-approved while it runs";
        addRules(result, allowed, toolList(valueAt(document, "allowed-tools")), true);
    }
    else
    {
        // .vscode/mcp.json names its list "servers", .github/mcp.json "mcpServers".
        McpServer server;
        server.source = source;
        server.dialect = Agent::Copilot;
        server.appliesTo = Agent::Copilot;
        addMcpServers(result, server, valueAt(document, "mcpServers"));
        addMcpServers(result, server, valueAt(document, "servers"));
    }
    return result;
}
