#include "permissions.h"
#include "permission_readers.h"
#include "../parsers/config_data.h"
#include "../../utils/string_utils.h"

#include <algorithm>

using nlohmann::json;

std::string_view toString(Decision decision)
{
    switch (decision)
    {
        case Decision::Allow: return "allow";
        case Decision::Ask:   return "ask";
        case Decision::Deny:  return "deny";
    }
    return "allow";
}

std::string_view toString(Effect effect)
{
    switch (effect)
    {
        case Effect::Permission:   return "permission";
        case Effect::Availability: return "availability";
    }
    return "permission";
}

std::string_view toString(Target target)
{
    switch (target)
    {
        case Target::Tool:    return "tool";
        case Target::Shell:   return "shell";
        case Target::File:    return "file";
        case Target::Mcp:     return "mcp";
        case Target::Network: return "network";
        case Target::Agent:   return "agent";
        case Target::Skill:   return "skill";
    }
    return "tool";
}

std::string_view toString(RuleStatus status)
{
    switch (status)
    {
        case RuleStatus::Active:     return "active";
        case RuleStatus::NeedsTrust: return "needs_trust";
        case RuleStatus::NoEffect:   return "no_effect";
    }
    return "active";
}

std::string_view toString(Scope scope)
{
    switch (scope)
    {
        case Scope::Agent:    return "agent";
        case Scope::Subagent: return "subagent";
        case Scope::Skill:    return "skill";
        case Scope::Command:  return "command";
    }
    return "agent";
}

// ---- Tool lists and names -------------------------------------------------------------

std::vector<std::string> toolList(const json& value)
{
    std::vector<std::string> tools;
    if (value.is_array())
    {
        for (const json& item : value)
        {
            if (item.is_string() && !trim(item.get<std::string>()).empty())
                tools.push_back(trim(item.get<std::string>()));
        }
        return tools;
    }
    if (!value.is_string())
        return tools;

    // Split on commas and spaces outside parentheses.
    std::string current;
    int depth = 0;
    for (char c : value.get<std::string>())
    {
        if (c == '(')
            ++depth;
        else if (c == ')' && depth > 0)
            --depth;
        if (depth == 0 && (c == ',' || c == ' ' || c == '\t'))
        {
            if (!current.empty())
                tools.push_back(current);
            current.clear();
        }
        else
            current += c;
    }
    if (!current.empty())
        tools.push_back(current);
    return tools;
}

// Tool names of each kind, lowercase, in every agent's spelling: Claude ("Bash"), Gemini
// ("run_shell_command", and its older class names "ShellTool"), Copilot ("execute", "shell").
static const std::vector<std::string> SHELL_TOOLS = {
    "bash", "powershell", "shell", "execute", "run_shell_command", "shelltool"};
static const std::vector<std::string> FILE_TOOLS = {
    "read", "edit", "write", "multiedit", "notebookedit", "glob", "grep", "ls", "search",
    "read_file", "write_file", "replace", "search_file_content", "grep_search", "list_directory",
    "read_many_files", "readfiletool", "writefiletool", "edittool", "globtool", "greptool", "lstool",
    "readmanyfilestool"};
static const std::vector<std::string> NETWORK_TOOLS = {
    "webfetch", "websearch", "web", "fetch", "url", "web_fetch", "google_web_search", "webfetchtool",
    "websearchtool", "domain"};
static const std::vector<std::string> AGENT_TOOLS = {"agent", "task"};
static const std::vector<std::string> SKILL_TOOLS = {"skill", "activate_skill"};

// True if name is one of names.
static bool isOneOf(const std::string& name, const std::vector<std::string>& names)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

Target toolTarget(const std::string& pattern)
{
    const std::string name = lowercase(pattern.substr(0, pattern.find('(')));
    if (startsWith(name, "mcp_") || name == "mcp" || name == "mcptool" || contains(name, "/"))
        return Target::Mcp;
    if (isOneOf(name, SHELL_TOOLS))
        return Target::Shell;
    if (isOneOf(name, FILE_TOOLS))
        return Target::File;
    if (isOneOf(name, NETWORK_TOOLS))
        return Target::Network;
    if (isOneOf(name, AGENT_TOOLS))
        return Target::Agent;
    if (isOneOf(name, SKILL_TOOLS))
        return Target::Skill;
    return Target::Tool;
}

// ---- Helpers for the readers ----------------------------------------------------------

json valueAt(const json& document, const std::string& path)
{
    const json* current = &document;
    size_t start = 0;
    while (true)
    {
        const size_t dot = path.find('.', start);
        const std::string key = path.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        if (!current->is_object() || !current->contains(key))
            return nullptr;
        current = &current->at(key);
        if (dot == std::string::npos)
            return *current;
        start = dot + 1;
    }
}

std::string asText(const json& value)
{
    return value.is_string() ? value.get<std::string>() : value.dump();
}

std::vector<std::string> stringsOf(const json& list)
{
    std::vector<std::string> strings;
    if (!list.is_array())
        return strings;
    for (const json& item : list)
    {
        if (item.is_string())
            strings.push_back(item.get<std::string>());
    }
    return strings;
}

json documentOf(const ConfigFile& file, const std::string& text)
{
    const ConfigData data = readConfigData(file.getPath(), text);
    if (!data.ok || !data.data.is_object())
        return nullptr;
    return data.data;
}

FilePermissions notParsed()
{
    FilePermissions result;
    result.ok = false;
    return result;
}

void addRules(FilePermissions& result, const PermissionRule& base, const std::vector<std::string>& patterns,
              bool targetFromPattern)
{
    for (const std::string& pattern : patterns)
    {
        PermissionRule rule = base;
        rule.pattern = pattern;
        if (targetFromPattern)
            rule.target = toolTarget(pattern);
        result.rules.push_back(rule);
    }
}

void addMode(FilePermissions& result, const AgentMode& base, const json& document, const std::string& path)
{
    addModeValue(result, base, path, valueAt(document, path));
}

void addModeValue(FilePermissions& result, const AgentMode& base, const std::string& key, const json& value)
{
    if (value.is_null())
        return;
    AgentMode mode = base;
    mode.key = key;
    mode.value = asText(value);
    result.modes.push_back(mode);
}

// What a hook handler runs: its first non-empty field among these, "" if none.
static std::string hookRun(const json& handler)
{
    const std::vector<std::string> fields = {"command", "bash", "powershell", "url", "type"};
    for (const std::string& field : fields)
    {
        const json value = valueAt(handler, field);
        if (value.is_string() && !value.get<std::string>().empty())
            return value.get<std::string>();
    }
    return "";
}

// Adds one handler of an event, unless it runs nothing.
static void addHookHandler(FilePermissions& result, const HookCheck& base, const std::string& event,
                           const std::string& matcher, const json& handler)
{
    HookCheck check = base;
    check.event = event;
    check.matcher = matcher;
    check.run = hookRun(handler);
    if (check.run.empty())
        return;
    const json condition = valueAt(handler, "if");
    check.condition = condition.is_string() ? condition.get<std::string>() : "";
    result.hooks.push_back(check);
}

void addHooks(FilePermissions& result, const HookCheck& base, const json& hooks)
{
    if (!hooks.is_object())
        return;
    for (auto event = hooks.begin(); event != hooks.end(); ++event)
    {
        if (!event.value().is_array())
            continue;
        for (const json& entry : event.value())
        {
            if (!entry.is_object())
                continue;
            const json matcherValue = valueAt(entry, "matcher");
            const std::string matcher = matcherValue.is_string() ? matcherValue.get<std::string>() : "";
            const json handlers = valueAt(entry, "hooks");
            if (handlers.is_array())
            {
                for (const json& handler : handlers)
                {
                    if (handler.is_object())
                        addHookHandler(result, base, event.key(), matcher, handler);
                }
            }
            else
                addHookHandler(result, base, event.key(), matcher, entry);
        }
    }
}

void addMcpServers(FilePermissions& result, const McpServer& base, const json& servers)
{
    if (!servers.is_object())
        return;
    const std::vector<std::string> urlFields = {"url", "httpUrl", "serverUrl"};
    for (auto entry = servers.begin(); entry != servers.end(); ++entry)
    {
        const json& settings = entry.value();
        if (!settings.is_object())
            continue;
        McpServer server = base;
        server.name = entry.key();
        for (const std::string& field : urlFields)
        {
            const json url = valueAt(settings, field);
            if (url.is_string() && !server.remote)
            {
                server.remote = true;
                server.run = url.get<std::string>();
            }
        }
        const json command = valueAt(settings, "command");
        if (!server.remote && command.is_string())
        {
            server.run = command.get<std::string>();
            for (const std::string& argument : stringsOf(valueAt(settings, "args")))
                server.run += " " + argument;
        }
        result.servers.push_back(server);
    }
}

void addIgnoreLines(FilePermissions& result, const PermissionRule& base, const std::string& text)
{
    for (const std::string& line : splitLines(text))
    {
        const std::string pattern = trim(line);
        if (pattern.empty() || pattern[0] == '#')
            continue;
        PermissionRule rule = base;
        rule.pattern = pattern;
        if (pattern[0] == '!')
        {
            rule.decision = Decision::Allow;
            rule.note = "takes files back out of the lines above";
        }
        else
            rule.decision = Decision::Deny;
        result.rules.push_back(rule);
    }
}

void addSubagentTools(FilePermissions& result, const PermissionRule& base, const json& tools,
                      const std::string& missingNote)
{
    PermissionRule rule = base;
    rule.key = "tools";
    rule.effect = Effect::Availability;
    const std::vector<std::string> list = toolList(tools);
    if (!list.empty())
    {
        addRules(result, rule, list, true);
        return;
    }
    rule.pattern = "*";
    rule.implicit = true;
    if (tools.is_array())
    {
        rule.decision = Decision::Deny;
        rule.note = "empty tools list: no tools";
    }
    else
        rule.note = missingNote;
    result.rules.push_back(rule);
}

// ---- Reading a file -------------------------------------------------------------------

bool mayDeclarePermissions(const ConfigFile& file)
{
    if (file.isSymlink())
        return false;
    switch (file.getType())
    {
        case ConfigType::Settings:
        case ConfigType::Subagent:
        case ConfigType::Skill:
        case ConfigType::Command:
        case ConfigType::Hook:
        case ConfigType::MCP:
            return true;
        default:
            return false;
    }
}

FilePermissions readPermissions(const ConfigFile& file, const std::string& text)
{
    // A plugin's files apply only once the plugin is installed; a link's text is its target.
    if (file.getType() == ConfigType::Plugin || file.isSymlink())
        return FilePermissions{};

    const Agents agent = file.getWrittenFor();
    if (agent == Agent::Claude)
        return readClaudePermissions(file, text);
    if (agent == Agent::Codex)
        return readCodexPermissions(file, text);
    if (agent == Agent::Gemini)
        return readGeminiPermissions(file, text);
    if (agent == Agent::Cursor)
        return readCursorPermissions(file, text);
    if (agent == Agent::Copilot)
        return readCopilotPermissions(file, text);
    if (agent == 0)
        return readSharedPermissions(file, text);
    return FilePermissions{};
}

// ---- Combining files ------------------------------------------------------------------

// True if rule turns off the MCP server named name: a list of servers turned off, or a
// Codex server's "enabled = false".
static bool turnsOffMcpServer(const PermissionRule& rule, const std::string& name)
{
    if (rule.target != Target::Mcp || rule.decision != Decision::Deny || rule.pattern != name)
        return false;
    return rule.key == "disabledMcpjsonServers" || rule.key == "disabledMcpServers" || rule.key == "mcp.excluded" ||
           rule.key == "mcp_servers." + name + ".enabled";
}

// Marks each server that a rule of another file, or of its own, turns off for some of its agents.
static void markMcpServersTurnedOff(RepoPermissions& combined)
{
    for (McpServer& server : combined.servers)
    {
        for (const PermissionRule& rule : combined.rules)
        {
            const Agents agents = rule.appliesTo & server.appliesTo;
            if (agents == 0 || rule.scope != Scope::Agent || !turnsOffMcpServer(rule, server.name))
                continue;
            server.disabledFor |= agents;
            const std::string by = rule.source + " " + rule.key;
            if (std::find(server.disabledBy.begin(), server.disabledBy.end(), by) == server.disabledBy.end())
                server.disabledBy.push_back(by);
        }
    }
}

// Makes the rules of .geminiignore NoEffect if Gemini's settings turn the file off.
static void applyRespectGeminiIgnore(RepoPermissions& combined)
{
    std::string turnedOffBy;
    for (const AgentMode& mode : combined.modes)
    {
        if (mode.key == "context.fileFiltering.respectGeminiIgnore" && mode.value == "false")
            turnedOffBy = mode.source;
    }
    if (turnedOffBy.empty())
        return;
    for (PermissionRule& rule : combined.rules)
    {
        if (rule.key == ".geminiignore")
        {
            rule.status = RuleStatus::NoEffect;
            rule.note = "turned off by respectGeminiIgnore in " + turnedOffBy;
        }
    }
}

RepoPermissions combinePermissions(const std::vector<FilePermissions>& files, Agents configured)
{
    RepoPermissions combined;
    for (const FilePermissions& file : files)
    {
        combined.rules.insert(combined.rules.end(), file.rules.begin(), file.rules.end());
        combined.modes.insert(combined.modes.end(), file.modes.begin(), file.modes.end());
        combined.hooks.insert(combined.hooks.end(), file.hooks.begin(), file.hooks.end());
        combined.servers.insert(combined.servers.end(), file.servers.begin(), file.servers.end());
    }
    markMcpServersTurnedOff(combined);
    applyRespectGeminiIgnore(combined);
    for (PermissionRule& rule : combined.rules)
        rule.subject = ruleSubject(rule);
    compareRules(combined, configured);
    return combined;
}

// ---- JSON output ----------------------------------------------------------------------

// The agent whose syntax it is, "" if none.
static std::string dialectName(Agents dialect)
{
    const std::vector<std::string_view> names = agentNames(dialect);
    return names.empty() ? "" : std::string(names.front());
}

// The names of agents, e.g. ["Claude", "Copilot"].
static json agentList(Agents agents)
{
    json list = json::array();
    for (std::string_view name : agentNames(agents))
        list.push_back(std::string(name));
    return list;
}

void to_json(json& j, const PermissionRule& rule)
{
    j = json{
        {"source", rule.source},
        {"dialect", dialectName(rule.dialect)},
        {"applies_to", agentList(rule.appliesTo)},
        {"scope", toString(rule.scope)},
        {"key", rule.key},
        {"decision", toString(rule.decision)},
        {"effect", toString(rule.effect)},
        {"target", toString(rule.target)},
        {"pattern", rule.pattern},
        {"implicit", rule.implicit},
        {"status", toString(rule.status)},
        {"note", rule.note},
        {"action", rule.subject.action},
        {"subjects", rule.subject.values}
    };
}

void to_json(json& j, const AgentMode& mode)
{
    j = json{
        {"source", mode.source},
        {"dialect", dialectName(mode.dialect)},
        {"applies_to", agentList(mode.appliesTo)},
        {"scope", toString(mode.scope)},
        {"key", mode.key},
        {"value", mode.value},
        {"status", toString(mode.status)},
        {"note", mode.note}
    };
}

void to_json(json& j, const HookCheck& hook)
{
    j = json{
        {"source", hook.source},
        {"dialect", dialectName(hook.dialect)},
        {"applies_to", agentList(hook.appliesTo)},
        {"scope", toString(hook.scope)},
        {"event", hook.event},
        {"matcher", hook.matcher},
        {"condition", hook.condition},
        {"run", hook.run},
        {"status", toString(hook.status)}
    };
}

void to_json(json& j, const McpServer& server)
{
    j = json{
        {"source", server.source},
        {"dialect", dialectName(server.dialect)},
        {"applies_to", agentList(server.appliesTo)},
        {"scope", toString(server.scope)},
        {"name", server.name},
        {"remote", server.remote},
        {"run", server.run},
        {"status", toString(server.status)},
        {"note", server.note},
        {"disabled_for", agentList(server.disabledFor)},
        {"disabled_by", server.disabledBy}
    };
}

void to_json(json& j, const FilePermissions& permissions)
{
    j = json{
        {"ok", permissions.ok},
        {"rules", permissions.rules},
        {"modes", permissions.modes},
        {"hooks", permissions.hooks},
        {"servers", permissions.servers},
        {"unread", permissions.unread}
    };
}

void to_json(json& j, const PermissionConflict& conflict)
{
    j = json{
        {"stricter", conflict.stricter},
        {"covered", conflict.covered},
        {"agents", agentList(conflict.agents)},
        {"sole_for", agentList(conflict.soleFor)}
    };
}

void to_json(json& j, const BroadGrant& grant)
{
    j = json{
        {"rule", grant.rule},
        {"agents", agentList(grant.agents)},
        {"exceptions", grant.exceptions}
    };
}

void to_json(json& j, const BroadRestriction& restriction)
{
    j = json{
        {"rule", restriction.rule},
        {"agents", agentList(restriction.agents)}
    };
}

void to_json(json& j, const SubjectComparison& comparison)
{
    j = json{
        {"target", toString(comparison.target)},
        {"subject", comparison.subject},
        {"action", comparison.action},
        {"denied", agentList(comparison.denied)},
        {"asked", agentList(comparison.asked)},
        {"allowed", agentList(comparison.allowed)},
        {"none", agentList(comparison.none)},
        {"differs", comparison.differs},
        {"rules", comparison.rules}
    };
}

void to_json(json& j, const AgentGroup& group)
{
    j = json{
        {"agents", agentList(group.agents)},
        {"rules", group.rules}
    };
}

void to_json(json& j, const FileDifference& difference)
{
    j = json{
        {"source", difference.source},
        {"groups", difference.groups}
    };
}

void to_json(json& j, const RepoPermissions& permissions)
{
    j = json{
        {"rules", permissions.rules},
        {"modes", permissions.modes},
        {"hooks", permissions.hooks},
        {"servers", permissions.servers},
        {"agents", agentList(permissions.agents)},
        {"conflicts", permissions.conflicts},
        {"conflicts_cut", permissions.conflictsCut},
        {"broad_grants", permissions.broadGrants},
        {"broad_restrictions", permissions.broadRestrictions},
        {"comparisons", permissions.comparisons},
        {"file_differences", permissions.fileDifferences}
    };
}
