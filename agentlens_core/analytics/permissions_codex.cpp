#include "permission_readers.h"

using nlohmann::json;

// Codex: .codex/config.toml, .codex/hooks.json and the custom agents of .codex/agents.
// The .rules files come later (Starlark). Codex reads a project's .codex folder only once
// the user trusts the project, so everything here is NeedsTrust.

static const char* const TRUST_NOTE = "Codex reads the project's .codex folder once the user trusts it";
static const char* const AGENT_OVERRIDE_NOTE = "a custom agent can't override the session's setting";

// approval_policy, with a note on the values Codex no longer takes.
static void addApprovalPolicy(FilePermissions& result, const AgentMode& base, const json& document)
{
    const json value = valueAt(document, "approval_policy");
    if (value.is_null())
        return;
    AgentMode mode = base;
    mode.key = "approval_policy";
    mode.value = asText(value);
    if (mode.value == "untrusted")
    {
        mode.status = RuleStatus::NoEffect;
        mode.note = "no longer supported; may stop Codex from starting";
    }
    else if (mode.value == "on-failure")
        mode.note = "deprecated";
    result.modes.push_back(mode);
}

// A permissions profile, [permissions.<name>]: filesystem paths and network domains.
static void addProfile(FilePermissions& result, const PermissionRule& baseRule, const AgentMode& baseMode,
                       const std::string& name, const json& profile)
{
    const std::string prefix = "permissions." + name;
    addModeValue(result, baseMode, prefix + ".extends", valueAt(profile, "extends"));

    // filesystem: path -> "read", "write" or "deny".
    const json filesystem = valueAt(profile, "filesystem");
    if (filesystem.is_object())
    {
        for (auto entry = filesystem.begin(); entry != filesystem.end(); ++entry)
        {
            if (!entry.value().is_string())
                continue;
            const std::string access = entry.value().get<std::string>();
            PermissionRule rule = baseRule;
            rule.key = prefix + ".filesystem";
            rule.target = Target::File;
            rule.pattern = entry.key();
            if (access == "deny")
                rule.decision = Decision::Deny;
            else
                rule.note = access == "write" ? "read and write" : "read only";
            result.rules.push_back(rule);
        }
    }

    addModeValue(result, baseMode, prefix + ".network.enabled", valueAt(profile, "network.enabled"));
    addModeValue(result, baseMode, prefix + ".network.mode", valueAt(profile, "network.mode"));

    // network.domains: {"allow": [...], "deny": [...]}, or domain -> "allow" or "deny".
    const json domains = valueAt(profile, "network.domains");
    if (!domains.is_object())
        return;
    PermissionRule domain = baseRule;
    domain.key = prefix + ".network.domains";
    domain.target = Target::Network;
    domain.note = "applies only when Codex's network proxy runs";
    if (domains.contains("allow") || domains.contains("deny"))
    {
        addRules(result, domain, stringsOf(valueAt(domains, "allow")), false);
        domain.decision = Decision::Deny;
        addRules(result, domain, stringsOf(valueAt(domains, "deny")), false);
        return;
    }
    for (auto entry = domains.begin(); entry != domains.end(); ++entry)
    {
        if (!entry.value().is_string())
            continue;
        PermissionRule rule = domain;
        rule.pattern = entry.key();
        rule.decision = entry.value().get<std::string>() == "deny" ? Decision::Deny : Decision::Allow;
        result.rules.push_back(rule);
    }
}

// [mcp_servers.<id>]: the servers, and which of their tools are on or off.
static void addServers(FilePermissions& result, const PermissionRule& baseRule, const AgentMode& baseMode,
                       const McpServer& baseServer, const json& servers)
{
    addMcpServers(result, baseServer, servers);
    if (!servers.is_object())
        return;
    for (auto entry = servers.begin(); entry != servers.end(); ++entry)
    {
        const std::string prefix = "mcp_servers." + entry.key();
        const json& server = entry.value();

        PermissionRule rule = baseRule;
        rule.effect = Effect::Availability;
        rule.target = Target::Mcp;
        if (valueAt(server, "enabled") == false)
        {
            PermissionRule off = rule;
            off.key = prefix + ".enabled";
            off.decision = Decision::Deny;
            off.pattern = entry.key();
            result.rules.push_back(off);
        }
        rule.key = prefix + ".enabled_tools";
        addRules(result, rule, stringsOf(valueAt(server, "enabled_tools")), false);
        rule.key = prefix + ".disabled_tools";
        rule.decision = Decision::Deny;
        addRules(result, rule, stringsOf(valueAt(server, "disabled_tools")), false);

        // Approval modes, by server and by tool: auto, prompt, writes or approve.
        addModeValue(result, baseMode, prefix + ".default_tools_approval_mode",
                     valueAt(server, "default_tools_approval_mode"));
        const json tools = valueAt(server, "tools");
        if (!tools.is_object())
            continue;
        for (auto tool = tools.begin(); tool != tools.end(); ++tool)
        {
            addModeValue(result, baseMode, prefix + ".tools." + tool.key() + ".approval_mode",
                         valueAt(tool.value(), "approval_mode"));
        }
    }
}

static FilePermissions readConfig(const std::string& source, const json& config)
{
    FilePermissions result;
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Codex;
    rule.appliesTo = Agent::Codex;
    rule.status = RuleStatus::NeedsTrust;
    rule.note = TRUST_NOTE;

    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Codex;
    mode.appliesTo = Agent::Codex;
    mode.status = RuleStatus::NeedsTrust;
    mode.note = TRUST_NOTE;

    addApprovalPolicy(result, mode, config);
    addMode(result, mode, config, "approvals_reviewer");
    addMode(result, mode, config, "sandbox_mode");
    addMode(result, mode, config, "sandbox_workspace_write.network_access");
    addMode(result, mode, config, "sandbox_workspace_write.exclude_tmpdir_env_var");
    addMode(result, mode, config, "sandbox_workspace_write.exclude_slash_tmp");
    addMode(result, mode, config, "web_search");
    addMode(result, mode, config, "default_permissions");
    const json features = valueAt(config, "features");
    if (features.is_object())
    {
        for (auto feature = features.begin(); feature != features.end(); ++feature)
            addModeValue(result, mode, "features." + feature.key(), feature.value());
    }

    PermissionRule roots = rule;
    roots.key = "sandbox_workspace_write.writable_roots";
    roots.target = Target::File;
    addRules(result, roots, stringsOf(valueAt(config, roots.key)), false);

    const json profiles = valueAt(config, "permissions");
    if (profiles.is_object())
    {
        for (auto profile = profiles.begin(); profile != profiles.end(); ++profile)
            addProfile(result, rule, mode, profile.key(), profile.value());
    }

    McpServer server;
    server.source = source;
    server.dialect = Agent::Codex;
    server.appliesTo = Agent::Codex;
    server.status = RuleStatus::NeedsTrust;
    server.note = TRUST_NOTE;
    addServers(result, rule, mode, server, valueAt(config, "mcp_servers"));

    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Codex;
    hook.appliesTo = Agent::Codex;
    hook.status = RuleStatus::NeedsTrust;
    addHooks(result, hook, valueAt(config, "hooks"));
    return result;
}

// A custom agent inherits the session's tools, sandbox and approval policy. It can only
// turn features off.
static FilePermissions readAgent(const std::string& source, const json& agent)
{
    FilePermissions result;
    PermissionRule rule;
    rule.source = source;
    rule.dialect = Agent::Codex;
    rule.appliesTo = Agent::Codex;
    rule.scope = Scope::Subagent;
    rule.effect = Effect::Availability;
    rule.status = RuleStatus::NeedsTrust;

    PermissionRule inherited = rule;
    inherited.key = "tools";
    inherited.pattern = "*";
    inherited.implicit = true;
    inherited.note = "inherits the session's tools, sandbox and approval policy";
    result.rules.push_back(inherited);

    AgentMode mode;
    mode.source = source;
    mode.dialect = Agent::Codex;
    mode.appliesTo = Agent::Codex;
    mode.scope = Scope::Subagent;
    mode.status = RuleStatus::NeedsTrust;

    const json features = valueAt(agent, "features");
    if (features.is_object())
    {
        for (auto feature = features.begin(); feature != features.end(); ++feature)
        {
            if (feature.value() == false)
            {
                PermissionRule off = rule;
                off.key = "features." + feature.key();
                off.decision = Decision::Deny;
                off.pattern = feature.key();
                result.rules.push_back(off);
            }
            else
                addModeValue(result, mode, "features." + feature.key(), feature.value());
        }
    }

    AgentMode ignored = mode;
    ignored.status = RuleStatus::NoEffect;
    ignored.note = AGENT_OVERRIDE_NOTE;
    addMode(result, ignored, agent, "sandbox_mode");
    addMode(result, ignored, agent, "approval_policy");

    McpServer server;
    server.source = source;
    server.dialect = Agent::Codex;
    server.appliesTo = Agent::Codex;
    server.scope = Scope::Subagent;
    server.status = RuleStatus::NoEffect;
    server.note = AGENT_OVERRIDE_NOTE;
    addMcpServers(result, server, valueAt(agent, "mcp_servers"));
    return result;
}

FilePermissions readCodexPermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const std::string name = file.getFilename();
    const ConfigType type = file.getType();
    const bool config = type == ConfigType::Settings && name == "config.toml";
    const bool hooks = type == ConfigType::Hook && name == "hooks.json";
    const bool agent = type == ConfigType::Subagent;
    if (!config && !hooks && !agent)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();
    if (config)
        return readConfig(source, document);
    if (agent)
        return readAgent(source, document);

    FilePermissions result;
    HookCheck hook;
    hook.source = source;
    hook.dialect = Agent::Codex;
    hook.appliesTo = Agent::Codex;
    hook.status = RuleStatus::NeedsTrust;
    addHooks(result, hook, valueAt(document, "hooks"));
    return result;
}
