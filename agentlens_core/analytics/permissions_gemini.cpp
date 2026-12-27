#include "permission_readers.h"
#include "../../utils/string_utils.h"

using nlohmann::json;

// Gemini CLI: .gemini/settings.json, the policy files of .gemini/policies, the subagents of
// .gemini/agents and .geminiignore.

static const char* const TRUST_NOTE = "Gemini ignores project settings in an untrusted folder";
static const char* const OLD_KEY_NOTE = "older key: the current docs describe only tools.*";
static const char* const POLICY_NOTE = "Gemini doesn't load a project's policies yet";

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

// ---- Policy files ----------------------------------------------------------------------

// A field that is a string or a list of strings, as a list: "git" -> {"git"}.
static std::vector<std::string> oneOrMany(const json& value)
{
    if (value.is_string())
        return {value.get<std::string>()};
    return stringsOf(value);
}

// The tool name of an MCP server's tool, in Gemini's wildcard form:
// ("github", "create_issue") -> "mcp_github_create_issue", ("github", "*") -> "mcp_github_*",
// ("*", "*") -> "mcp_*". A name that already starts with "mcp_" stays as it is.
static std::string mcpToolName(const std::string& server, const std::string& tool)
{
    if (startsWith(tool, "mcp_"))
        return tool;
    if (server == "*" && tool == "*")
        return "mcp_*";
    return "mcp_" + server + "_" + tool;
}

// "allow" -> Allow, "ask_user" -> Ask, "deny" -> Deny. False for anything else.
static bool readDecision(const json& value, Decision& decision)
{
    if (value == "allow")
        decision = Decision::Allow;
    else if (value == "ask_user")
        decision = Decision::Ask;
    else if (value == "deny")
        decision = Decision::Deny;
    else
        return false;
    return true;
}

// What narrows a policy rule, as a note: its priority, modes, subagent and patterns.
static std::string policyNote(const json& entry)
{
    std::string note = POLICY_NOTE;
    const json priority = valueAt(entry, "priority");
    if (priority.is_number_integer())
        note += "; priority " + std::to_string(priority.get<long long>());
    const std::vector<std::string> modes = stringsOf(valueAt(entry, "modes"));
    if (!modes.empty())
    {
        note += "; only in mode";
        for (size_t i = 0; i < modes.size(); ++i)
            note += (i == 0 ? " " : ", ") + modes[i];
    }
    const json interactive = valueAt(entry, "interactive");
    if (interactive.is_boolean())
        note += interactive.get<bool>() ? "; interactive runs only" : "; headless runs only";
    const json subagent = valueAt(entry, "subagent");
    if (subagent.is_string())
        note += "; only in subagent " + subagent.get<std::string>();
    const json commandRegex = valueAt(entry, "commandRegex");
    if (commandRegex.is_string())
        note += "; command matches " + commandRegex.get<std::string>();
    const json argsPattern = valueAt(entry, "argsPattern");
    if (argsPattern.is_string())
        note += "; arguments match " + argsPattern.get<std::string>();
    return note;
}

// One [[rule]] table: one rule per tool, or per tool and command prefix.
static void addPolicyRule(FilePermissions& result, const PermissionRule& base, const json& entry, size_t number)
{
    const std::string where = "rule " + std::to_string(number) + ": ";
    PermissionRule rule = base;
    if (!entry.is_object())
    {
        result.unread.push_back(where + "not a table");
        return;
    }
    if (!readDecision(valueAt(entry, "decision"), rule.decision))
    {
        result.unread.push_back(where + "no valid decision");
        return;
    }
    std::vector<std::string> tools = oneOrMany(valueAt(entry, "toolName"));
    const json mcpName = valueAt(entry, "mcpName");
    if (mcpName.is_string())
    {
        if (tools.empty())
            tools.push_back("*");
        for (std::string& tool : tools)
            tool = mcpToolName(mcpName.get<std::string>(), tool);
    }
    if (tools.empty())
    {
        result.unread.push_back(where + "no toolName or mcpName");
        return;
    }

    // A deny that names no arguments takes the tool away from the model altogether.
    const std::vector<std::string> prefixes = oneOrMany(valueAt(entry, "commandPrefix"));
    const bool narrowed = !prefixes.empty() || valueAt(entry, "commandRegex").is_string() ||
                          valueAt(entry, "argsPattern").is_string();
    rule.effect = rule.decision == Decision::Deny && !narrowed ? Effect::Availability : Effect::Permission;
    rule.key = "rule";
    rule.note = policyNote(entry);

    std::vector<std::string> patterns;
    for (const std::string& tool : tools)
    {
        if (prefixes.empty())
            patterns.push_back(tool);
        for (const std::string& prefix : prefixes)
            patterns.push_back(tool + "(" + prefix + ")");
    }
    addRules(result, rule, patterns, true);
}

static FilePermissions readPolicy(const std::string& source, const json& policy)
{
    FilePermissions result;
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Gemini;
    rule.appliesTo = Agent::Gemini;
    rule.status = RuleStatus::NoEffect;

    const json rules = valueAt(policy, "rule");
    if (rules.is_array())
    {
        for (size_t i = 0; i < rules.size(); ++i)
            addPolicyRule(result, rule, rules[i], i + 1);
    }
    else if (rules.is_object())
        addPolicyRule(result, rule, rules, 1);
    if (policy.contains("rules"))
        result.unread.push_back("[[rules]]: Gemini reads [[rule]] tables");
    return result;
}

// .gemini/policies/<name>.toml
static bool isPolicyFile(const ConfigFile& file)
{
    return file.getType() == ConfigType::Settings && file.getPath().parent_path().filename() == "policies" &&
           endsWith(file.getFilename(), ".toml");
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
    const bool policy = isPolicyFile(file);
    const bool subagent = type == ConfigType::Subagent;
    if (!settings && !policy && !subagent)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (settings)
        return readSettings(source, document);
    if (policy)
        return readPolicy(source, document);
    return readSubagent(source, document);
}
