#include "permission_readers.h"

using nlohmann::json;

// Gemini CLI: .gemini/settings.json, the subagents of .gemini/agents and .geminiignore.
// The policy files (.gemini/policies) come later.

static const char* const TRUST_NOTE = "Gemini ignores project settings in an untrusted folder";
static const char* const OLD_KEY_NOTE = "older key: the current docs describe only tools.*";

// The tool lists of settings under these keys: the current tools.core, tools.allowed and
// tools.exclude, or the older top-level coreTools, allowedTools and excludeTools.
static void addToolLists(FilePermissions& result, const PermissionRule& base, const json& settings,
                         const std::string& coreKey, const std::string& allowedKey, const std::string& excludeKey)
{
    PermissionRule core = base;
    core.key = coreKey;
    core.effect = Effect::Availability;
    if (core.note.empty())
        core.note = "only the built-in tools listed are available";
    addRules(result, core, stringsOf(valueAt(settings, coreKey)), true);

    PermissionRule allowed = base;
    allowed.key = allowedKey;
    if (allowed.note.empty())
        allowed.note = "runs without asking";
    addRules(result, allowed, stringsOf(valueAt(settings, allowedKey)), true);

    PermissionRule excluded = base;
    excluded.key = excludeKey;
    excluded.decision = Decision::Deny;
    excluded.effect = Effect::Availability;
    addRules(result, excluded, stringsOf(valueAt(settings, excludeKey)), true);
}

// mcpServers: the servers, the ones trusted to skip confirmations, and their tool lists.
static void addServers(FilePermissions& result, const PermissionRule& baseRule, const McpServer& baseServer,
                       const json& servers)
{
    addMcpServers(result, baseServer, servers);
    if (!servers.is_object())
        return;
    for (auto entry = servers.begin(); entry != servers.end(); ++entry)
    {
        const std::string prefix = "mcpServers." + entry.key();
        PermissionRule rule = baseRule;
        rule.target = Target::Mcp;
        if (valueAt(entry.value(), "trust") == true)
        {
            PermissionRule trusted = rule;
            trusted.key = prefix + ".trust";
            trusted.pattern = entry.key();
            trusted.note = "its tools run without asking";
            result.rules.push_back(trusted);
        }
        rule.effect = Effect::Availability;
        rule.key = prefix + ".includeTools";
        addRules(result, rule, stringsOf(valueAt(entry.value(), "includeTools")), false);
        rule.key = prefix + ".excludeTools";
        rule.decision = Decision::Deny;
        addRules(result, rule, stringsOf(valueAt(entry.value(), "excludeTools")), false);
    }
}

static FilePermissions readSettings(const std::string& source, const json& settings)
{
    FilePermissions result;
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Gemini;
    rule.appliesTo = Agent::Gemini;
    rule.status = RuleStatus::NeedsTrust;

    addToolLists(result, rule, settings, "tools.core", "tools.allowed", "tools.exclude");
    PermissionRule older = rule;
    older.note = OLD_KEY_NOTE;
    addToolLists(result, older, settings, "coreTools", "allowedTools", "excludeTools");

    PermissionRule confirm = rule;
    confirm.key = "tools.confirmationRequired";
    confirm.decision = Decision::Ask;
    addRules(result, confirm, stringsOf(valueAt(settings, confirm.key)), true);

    PermissionRule paths = rule;
    paths.key = "tools.sandboxAllowedPaths";
    paths.target = Target::File;
    addRules(result, paths, stringsOf(valueAt(settings, paths.key)), false);

    PermissionRule mcp = rule;
    mcp.effect = Effect::Availability;
    mcp.target = Target::Mcp;
    mcp.key = "mcp.allowed";
    addRules(result, mcp, stringsOf(valueAt(settings, mcp.key)), false);
    mcp.key = "mcp.excluded";
    mcp.decision = Decision::Deny;
    addRules(result, mcp, stringsOf(valueAt(settings, mcp.key)), false);

    McpServer server;
    server.source = source;
    server.dialect = Agent::Gemini;
    server.appliesTo = Agent::Gemini;
    server.status = RuleStatus::NeedsTrust;
    server.note = TRUST_NOTE;
    addServers(result, rule, server, valueAt(settings, "mcpServers"));

    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Gemini;
    mode.appliesTo = Agent::Gemini;
    mode.status = RuleStatus::NeedsTrust;
    mode.note = TRUST_NOTE;
    const json approval = valueAt(settings, "general.defaultApprovalMode");
    if (!approval.is_null())
    {
        AgentMode chosen = mode;
        chosen.key = "general.defaultApprovalMode";
        chosen.value = asText(approval);
        if (chosen.value == "yolo")
        {
            chosen.status = RuleStatus::NoEffect;
            chosen.note = "YOLO mode can only be turned on from the command line";
        }
        result.modes.push_back(chosen);
    }
    addMode(result, mode, settings, "tools.sandbox");
    addMode(result, mode, settings, "tools.sandboxNetworkAccess");
    addMode(result, mode, settings, "security.toolSandboxing");
    addMode(result, mode, settings, "security.disableYoloMode");
    addMode(result, mode, settings, "security.disableAlwaysAllow");
    addMode(result, mode, settings, "security.enablePermanentToolApproval");
    addMode(result, mode, settings, "security.folderTrust.enabled");
    addMode(result, mode, settings, "context.fileFiltering.respectGeminiIgnore");

    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Gemini;
    hook.appliesTo = Agent::Gemini;
    hook.status = RuleStatus::NeedsTrust;
    addHooks(result, hook, valueAt(settings, "hooks"));
    return result;
}

static FilePermissions readSubagent(const std::string& source, const json& fields)
{
    FilePermissions result;
    PermissionRule tools;
    tools.source = source;
    tools.dialect = Agent::Gemini;
    tools.appliesTo = Agent::Gemini;
    tools.scope = Scope::Subagent;
    addSubagentTools(result, tools, valueAt(fields, "tools"), "no tools field: every tool of the session");

    McpServer server;
    server.source = source;
    server.dialect = Agent::Gemini;
    server.appliesTo = Agent::Gemini;
    server.scope = Scope::Subagent;
    addMcpServers(result, server, valueAt(fields, "mcpServers"));
    return result;
}

FilePermissions readGeminiPermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const std::string name = file.getFilename();
    const ConfigType type = file.getType();

    if (name == ".geminiignore")
    {
        FilePermissions result;
        PermissionRule rule;
        rule.source = source;
        rule.dialect = Agent::Gemini;
        rule.appliesTo = Agent::Gemini;
        rule.key = ".geminiignore";
        rule.target = Target::File;
        rule.note = "left out by the tools that support it";
        addIgnoreLines(result, rule, text);
        return result;
    }

    const bool settings = type == ConfigType::Settings && name == "settings.json";
    const bool subagent = type == ConfigType::Subagent;
    if (!settings && !subagent)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (settings)
        return readSettings(source, document);
    return readSubagent(source, document);
}
