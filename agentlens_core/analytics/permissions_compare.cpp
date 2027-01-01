#include "permissions.h"
#include "permission_readers.h"
#include "../../utils/string_utils.h"

#include <algorithm>
#include <map>

using nlohmann::json;

// Rule subjects in one form for every agent, and the comparisons made with them: conflicts
// (a rule a stricter one covers), what each agent decides about a subject, and files that
// give their agents different rules.

// ---- Subjects -------------------------------------------------------------------------

// File tools that change files, lowercase; the other file tools only read.
static const std::vector<std::string> WRITE_TOOLS = {
    "edit", "write", "multiedit", "notebookedit", "write_file", "replace", "edittool", "writefiletool"};
// File tools whose name alone means every file: Claude applies Read rules to Grep and Glob too.
static const std::vector<std::string> EVERY_FILE_TOOLS = {
    "read", "edit", "write", "read_file", "write_file", "replace", "readfiletool", "writefiletool", "edittool"};

// True if name is one of names.
static bool isOneOf(const std::string& name, const std::vector<std::string>& names)
{
    return std::find(names.begin(), names.end(), name) != names.end();
}

// A tool pattern split into its name and what is in its parentheses.
// "Bash(git push:*)" -> name "Bash", spec "git push:*", hasSpec true; "Read" -> hasSpec false
struct ToolPattern
{
    std::string name;
    std::string spec;
    bool hasSpec = false;
};

static ToolPattern splitTool(const std::string& pattern)
{
    ToolPattern tool;
    const size_t open = pattern.find('(');
    const size_t close = pattern.rfind(')');
    if (open == std::string::npos || close == std::string::npos || close < open)
    {
        tool.name = trim(pattern);
        return tool;
    }
    tool.name = trim(pattern.substr(0, open));
    tool.spec = trim(pattern.substr(open + 1, close - open - 1));
    tool.hasSpec = true;
    return tool;
}

// A shell command or prefix: "git push:*" -> "git push *", "npm test" -> "npm test" (exact),
// and with alwaysPrefix "git" -> "git *". "" and "*" give "*".
static std::string shellCommand(const std::string& text, bool alwaysPrefix)
{
    std::string command = trim(text);
    if (command.empty() || command == "*")
        return "*";
    if (endsWith(command, ":*"))
        return trim(command.substr(0, command.size() - 2)) + " *";
    if (alwaysPrefix && !endsWith(command, "*"))
        return command + " *";
    return command;
}

// A Cursor terminal allowlist entry, where ":" separates the command from an argument glob.
// "git" -> "git *", "npm:install*" -> "npm install*"
static std::string cursorCommand(const std::string& entry)
{
    std::string command = trim(entry);
    const size_t colon = command.find(':');
    if (colon != std::string::npos)
        command = command.substr(0, colon) + " " + command.substr(colon + 1);
    return shellCommand(command, true);
}

// The commands of a Codex prefix_rule pattern, written as JSON, one per alternative.
// ["gh","pr",["view","list"]] -> {"gh pr view *", "gh pr list *"}; {} if there are too many.
static std::vector<std::string> codexCommands(const std::string& pattern)
{
    const json words = json::parse(pattern, nullptr, false);
    std::vector<std::string> commands;
    if (!words.is_array() || words.empty())
        return commands;
    commands.push_back("");
    for (const json& word : words)
    {
        std::vector<std::string> choices;
        if (word.is_string())
            choices.push_back(word.get<std::string>());
        else
            choices = stringsOf(word);
        if (choices.empty())
            return {};
        std::vector<std::string> longer;
        for (const std::string& start : commands)
        {
            for (const std::string& choice : choices)
                longer.push_back(start.empty() ? choice : start + " " + choice);
        }
        if (longer.size() > MAX_SUBJECT_VALUES)
            return {};
        commands = longer;
    }
    for (std::string& command : commands)
        command += " *";
    return commands;
}

// A path in one form: "./.env", "/.env" and "**/.env" -> ".env"; "src/" -> "src"; "**" -> "*".
static std::string normalPath(const std::string& text)
{
    std::string path = trim(text);
    while (startsWith(path, "./"))
        path = path.substr(2);
    if (startsWith(path, "**/"))
        path = path.substr(3);
    if (startsWith(path, "/") && !startsWith(path, "//"))
        path = path.substr(1);
    while (path.size() > 1 && endsWith(path, "/"))
        path.pop_back();
    if (path.empty() || path == "**")
        return "*";
    return path;
}

// A host in one form: "https://GitHub.com/x" -> "github.com", "domain:x.com" -> "x.com".
static std::string normalHost(const std::string& text)
{
    std::string host = lowercase(trim(text));
    if (startsWith(host, "domain:"))
        host = host.substr(7);
    const size_t scheme = host.find("://");
    if (scheme != std::string::npos)
        host = host.substr(scheme + 3);
    const size_t slash = host.find('/');
    if (slash != std::string::npos)
        host = host.substr(0, slash);
    return host.empty() ? "*" : host;
}

// An MCP tool name as "server/tool": Claude "mcp__github__create_issue" and "mcp__github",
// Gemini "mcp_github_*", Copilot "github/*". "*" for every MCP tool.
static std::string mcpToolName(const std::string& name)
{
    const std::string lower = lowercase(name);
    if (lower == "mcp" || lower == "mcptool" || name == "*")
        return "*";
    if (startsWith(name, "mcp__"))
    {
        const std::string rest = name.substr(5);
        const size_t split = rest.find("__");
        if (split == std::string::npos)
            return rest + "/*";
        const std::string tool = rest.substr(split + 2);
        return rest.substr(0, split) + "/" + (tool.empty() ? "*" : tool);
    }
    if (startsWith(name, "mcp_"))
    {
        const std::string rest = name.substr(4);
        if (rest == "*")
            return "*";
        const size_t split = rest.find('_');
        if (split == std::string::npos)
            return rest + "/*";
        return rest.substr(0, split) + "/" + rest.substr(split + 1);
    }
    return name;
}

// The server named in a key such as "mcp_servers.github.enabled_tools" or
// "mcpServers.github.includeTools", "" if none.
static std::string serverInKey(const std::string& key)
{
    std::string rest;
    if (startsWith(key, "mcp_servers."))
        rest = key.substr(12);
    else if (startsWith(key, "mcpServers."))
        rest = key.substr(11);
    else
        return "";
    const size_t dot = rest.rfind('.');
    return dot == std::string::npos ? rest : rest.substr(0, dot);
}

// An MCP rule written without a tool name: a server name, or Cursor's "server:tool".
static std::string mcpListEntry(const PermissionRule& rule)
{
    const std::string entry = trim(rule.pattern);
    if (rule.key == "mcpAllowlist")
    {
        const size_t colon = entry.find(':');
        if (colon == std::string::npos)
            return "";
        const std::string server = entry.substr(0, colon);
        const std::string tool = entry.substr(colon + 1);
        if (server == "*" && tool == "*")
            return "*";
        return server + "/" + tool;
    }
    const std::string server = serverInKey(rule.key);
    const bool toolList = endsWith(rule.key, "_tools") || endsWith(rule.key, "Tools");
    if (!server.empty() && toolList)
        return server + "/" + entry;
    return entry + "/*";
}

// What a file rule written without a tool name gives access to, from its key or note.
static std::string fileAction(const PermissionRule& rule)
{
    if (rule.note == "read and write")
        return "";
    if (rule.note == "read only" || endsWith(rule.key, "Read"))
        return "read";
    if (endsWith(rule.key, "Write") || endsWith(rule.key, "writable_roots"))
        return "write";
    return "";
}

// True if the pattern is a tool name (with or without parentheses) of the rule's target,
// false if it is an entry of a list whose key gives the target (a path, a host, a server).
static bool isToolPattern(const PermissionRule& rule)
{
    if (rule.target == Target::Tool)
        return true;
    if (rule.target == Target::Shell && startsWith(rule.pattern, "["))
        return false;
    return toolTarget(rule.pattern) == rule.target;
}

// The subject of a rule written as a tool name.
static RuleSubject toolSubject(const PermissionRule& rule)
{
    RuleSubject subject;
    const ToolPattern tool = splitTool(rule.pattern);
    const std::string name = lowercase(tool.name);
    switch (rule.target)
    {
        case Target::Shell:
            subject.values.push_back(tool.hasSpec ? shellCommand(tool.spec, rule.dialect == Agent::Gemini) : "*");
            break;
        case Target::File:
            subject.action = isOneOf(name, WRITE_TOOLS) ? "write" : "read";
            if (tool.hasSpec)
                subject.values.push_back(normalPath(tool.spec));
            else
                subject.values.push_back(isOneOf(name, EVERY_FILE_TOOLS) ? "*" : name);
            break;
        case Target::Network:
            subject.action = contains(name, "search") ? "search" : "fetch";
            subject.values.push_back(tool.hasSpec ? normalHost(tool.spec) : "*");
            break;
        case Target::Mcp:
            subject.values.push_back(mcpToolName(tool.name));
            break;
        case Target::Agent:
        case Target::Skill:
            subject.values.push_back(tool.hasSpec ? tool.spec : "*");
            break;
        case Target::Tool:
            if (tool.name == "*")
                subject.values.push_back("*");
            else
                subject.values.push_back(tool.hasSpec ? name + "(" + tool.spec + ")" : name);
            break;
    }
    return subject;
}

// The subject of a rule written as an entry of a list: a command, path, host or server.
static RuleSubject listSubject(const PermissionRule& rule)
{
    RuleSubject subject;
    switch (rule.target)
    {
        case Target::Shell:
            if (rule.key == "prefix_rule")
                subject.values = codexCommands(rule.pattern);
            else if (rule.key == "terminalAllowlist")
                subject.values.push_back(cursorCommand(rule.pattern));
            else
                subject.values.push_back(shellCommand(rule.pattern, true));
            break;
        case Target::File:
            subject.action = fileAction(rule);
            subject.values.push_back(normalPath(rule.pattern));
            break;
        case Target::Network:
            subject.values.push_back(normalHost(rule.pattern));
            break;
        case Target::Mcp:
        {
            const std::string name = mcpListEntry(rule);
            if (!name.empty())
                subject.values.push_back(name);
            break;
        }
        case Target::Agent:
        case Target::Skill:
        case Target::Tool:
            subject.values.push_back(trim(rule.pattern));
            break;
    }
    return subject;
}

RuleSubject ruleSubject(const PermissionRule& rule)
{
    // An ignore file's "!" line takes files back out of the lines above: it allows nothing new.
    const bool ignoreFile = rule.key == ".cursorignore" || rule.key == ".geminiignore";
    if (ignoreFile && startsWith(rule.pattern, "!"))
        return RuleSubject{};
    if (trim(rule.pattern).empty())
        return RuleSubject{};
    return isToolPattern(rule) ? toolSubject(rule) : listSubject(rule);
}

// ---- Covering -------------------------------------------------------------------------

// True if the value wider matches everything covered matches, for a target.
static bool valueCovers(Target target, const std::string& wider, const std::string& covered)
{
    if (wider == covered || wider == "*")
        return true;
    switch (target)
    {
        case Target::Shell:
            if (endsWith(wider, " *"))
            {
                const std::string stem = wider.substr(0, wider.size() - 2);
                return covered == stem || startsWith(covered, stem + " ");
            }
            if (endsWith(wider, "*"))
                return startsWith(covered, wider.substr(0, wider.size() - 1));
            return false;
        case Target::File:
            if (endsWith(wider, "/**") || endsWith(wider, "/*"))
                return startsWith(covered, wider.substr(0, wider.rfind('/') + 1));
            return false;
        case Target::Network:
            return startsWith(wider, "*.") && endsWith(covered, wider.substr(1));
        case Target::Mcp:
            return endsWith(wider, "/*") && startsWith(covered, wider.substr(0, wider.size() - 1));
        default:
            return false;
    }
}

// True if one of the values is "*".
static bool hasEvery(const std::vector<std::string>& values)
{
    return std::find(values.begin(), values.end(), "*") != values.end();
}

bool subjectCovers(const PermissionRule& wider, const PermissionRule& covered)
{
    if (wider.subject.values.empty() || covered.subject.values.empty())
        return false;
    // "*" written as a tool means every tool, of every target.
    if (wider.target == Target::Tool && hasEvery(wider.subject.values))
        return true;
    if (wider.target != covered.target)
        return false;
    if (!wider.subject.action.empty() && wider.subject.action != covered.subject.action)
        return false;
    for (const std::string& value : covered.subject.values)
    {
        bool found = false;
        for (const std::string& widerValue : wider.subject.values)
        {
            if (valueCovers(wider.target, widerValue, value))
                found = true;
        }
        if (!found)
            return false;
    }
    return true;
}

// ---- Comparing ------------------------------------------------------------------------

// 0 for allow, 1 for ask, 2 for deny: the stricter decision wins.
static int strictness(Decision decision)
{
    switch (decision)
    {
        case Decision::Allow: return 0;
        case Decision::Ask:   return 1;
        case Decision::Deny:  return 2;
    }
    return 0;
}

// True if a rule takes part in comparisons: it applies and its subject is known.
static bool isCompared(const PermissionRule& rule)
{
    return rule.status != RuleStatus::NoEffect && !rule.subject.values.empty();
}

// True if the rule stricter means covered never applies for the agents they share.
static bool overrides(const PermissionRule& stricter, const PermissionRule& covered)
{
    if (strictness(stricter.decision) <= strictness(covered.decision))
        return false;
    // A list of the tools that exist isn't an approval: asking first is how they work.
    if (covered.effect == Effect::Availability && stricter.decision != Decision::Deny)
        return false;
    return subjectCovers(stricter, covered);
}

// Wildcards over a whole target, a server's tools, or all arguments of a command.
static bool isBroadPermission(const PermissionRule& rule)
{
    if (rule.effect != Effect::Permission || rule.implicit)
        return false;
    for (const std::string& value : rule.subject.values)
    {
        if (value == "*")
            return true;
        if (rule.target == Target::Shell && endsWith(value, " *") && value.find(' ') == value.size() - 2)
            return true;
        if (rule.target == Target::Mcp && endsWith(value, "/*"))
            return true;
    }
    return false;
}

// Find the strictest cover per agent, counting other covers even after a deny wins.
// A narrower restriction inside a broad grant is an exception, not a conflict.
static void findRestrictions(RepoPermissions& combined)
{
    const std::vector<PermissionRule>& rules = combined.rules;
    std::vector<size_t> candidates;
    for (Decision decision : {Decision::Deny, Decision::Ask})
    {
        for (size_t index = 0; index < rules.size(); ++index)
        {
            if (rules[index].decision == decision && isCompared(rules[index]))
                candidates.push_back(index);
        }
    }
    for (size_t index = 0; index < rules.size(); ++index)
    {
        const PermissionRule& rule = rules[index];
        const Agents agents = rule.appliesTo & combined.agents;
        if (!agents || !isCompared(rule))
            continue;
        const bool broad = isBroadPermission(rule);
        if (rule.decision == Decision::Deny)
        {
            if (broad)
                combined.broadRestrictions.push_back(BroadRestriction{index, agents});
            continue;
        }
        BroadGrant grant;
        grant.rule = index;
        Agents covered = 0;
        Agents multiple = 0;
        const size_t first = combined.conflicts.size();
        for (size_t candidate : candidates)
        {
            const PermissionRule& other = rules[candidate];
            const Agents shared = agents & other.appliesTo;
            if (!shared || (other.scope != Scope::Agent && other.source != rule.source))
                continue;
            if (overrides(other, rule))
            {
                multiple |= shared & covered;
                const Agents newlyCovered = shared & ~covered;
                covered |= shared;
                if (!newlyCovered)
                    continue;
                if (combined.conflicts.size() < MAX_CONFLICTS)
                    combined.conflicts.push_back(PermissionConflict{candidate, index, newlyCovered});
                else
                    combined.conflictsCut = true;
            }
            else if (broad && rule.decision == Decision::Allow && subjectCovers(rule, other))
                grant.exceptions.push_back(candidate);
        }
        for (size_t i = first; i < combined.conflicts.size(); ++i)
            combined.conflicts[i].soleFor = combined.conflicts[i].agents & ~multiple;
        const Agents remaining = agents & ~covered;
        if (!broad || !remaining)
            continue;
        if (rule.decision == Decision::Ask)
            combined.broadRestrictions.push_back(BroadRestriction{index, remaining});
        else
        {
            grant.agents = remaining;
            combined.broadGrants.push_back(std::move(grant));
        }
    }
}

// Every agent any record applies to.
static Agents agentsOf(const RepoPermissions& combined)
{
    Agents agents = 0;
    for (const PermissionRule& rule : combined.rules)
        agents |= rule.appliesTo;
    for (const AgentMode& mode : combined.modes)
        agents |= mode.appliesTo;
    for (const HookCheck& hook : combined.hooks)
        agents |= hook.appliesTo;
    for (const McpServer& server : combined.servers)
        agents |= server.appliesTo;
    return agents;
}

// The agents' bits, one by one: Agent::Claude | Agent::Cursor -> {Agent::Claude, Agent::Cursor}.
static std::vector<Agents> eachAgent(Agents agents)
{
    std::vector<Agents> bits;
    for (Agents bit = 1; bit != 0 && bit <= agents; bit <<= 1)
    {
        if ((agents & bit) != 0)
            bits.push_back(bit);
    }
    return bits;
}

// Number of categories (denied, asked, allowed, none) that hold at least one agent.
static int filledCategories(const SubjectComparison& comparison)
{
    int filled = 0;
    if (comparison.denied != 0)
        ++filled;
    if (comparison.asked != 0)
        ++filled;
    if (comparison.allowed != 0)
        ++filled;
    if (comparison.none != 0)
        ++filled;
    return filled;
}

// Match each subject separately, even when it came from a rule with several alternatives.
static void addCoveringRules(const std::vector<PermissionRule>& rules, SubjectComparison& comparison)
{
    PermissionRule subject;
    subject.target = comparison.target;
    subject.subject.action = comparison.action;
    subject.subject.values = {comparison.subject};
    for (size_t index = 0; index < rules.size(); ++index)
    {
        const PermissionRule& wider = rules[index];
        if (wider.scope == Scope::Agent && isCompared(wider) && subjectCovers(wider, subject))
            comparison.rules.push_back(index);
    }
}

// Sorts each agent of the repository by its strictest rule among those of a subject.
static void decideByAgent(const std::vector<PermissionRule>& rules, Agents repoAgents, SubjectComparison& comparison)
{
    for (Agents agent : eachAgent(repoAgents))
    {
        int strictest = -1;
        for (size_t index : comparison.rules)
        {
            if ((rules[index].appliesTo & agent) != 0)
                strictest = std::max(strictest, strictness(rules[index].decision));
        }
        if (strictest == 2)
            comparison.denied |= agent;
        else if (strictest == 1)
            comparison.asked |= agent;
        else if (strictest == 0)
            comparison.allowed |= agent;
        else
            comparison.none |= agent;
    }
}

// Keep every declared subject, including grants shared by all agents. Split file and
// network actions when specified, so a write denial cannot hide a read allowance.
static void findComparisons(RepoPermissions& combined)
{
    std::vector<SubjectComparison> groups;
    std::map<std::pair<Target, std::string>, size_t> groupOf;
    for (size_t index = 0; index < combined.rules.size(); ++index)
    {
        const PermissionRule& rule = combined.rules[index];
        if (rule.scope != Scope::Agent || !isCompared(rule) || !(rule.appliesTo & combined.agents))
            continue;
        for (const std::string& value : rule.subject.values)
        {
            const auto [it, added] = groupOf.emplace(std::make_pair(rule.target, value), groups.size());
            if (added)
            {
                SubjectComparison group;
                group.target = rule.target;
                group.subject = value;
                groups.push_back(group);
            }
            groups[it->second].rules.push_back(index);
        }
    }
    for (const SubjectComparison& group : groups)
    {
        std::vector<std::string> actions;
        bool general = false;
        for (size_t index : group.rules)
        {
            const std::string& action = combined.rules[index].subject.action;
            if (action.empty())
                general = true;
            else if (!isOneOf(action, actions))
                actions.push_back(action);
        }
        if (actions.empty())
            actions.push_back("");
        else if (general && group.target == Target::File)
            actions = {"read", "write"};
        else if (general && group.target == Target::Network)
            actions = {"fetch", "search"};
        for (const std::string& action : actions)
        {
            SubjectComparison comparison;
            comparison.target = group.target;
            comparison.subject = group.subject;
            comparison.action = action;
            addCoveringRules(combined.rules, comparison);
            decideByAgent(combined.rules, combined.agents, comparison);
            comparison.differs = filledCategories(comparison) > 1;
            combined.comparisons.push_back(std::move(comparison));
        }
    }
}

// Groups the agents of a file's scoped rules by the rules each one gets, and keeps the
// files where the agents don't all get the same ones.
static void findFileDifferences(RepoPermissions& combined)
{
    std::vector<std::string> sources;
    for (const PermissionRule& rule : combined.rules)
    {
        if (rule.scope != Scope::Agent && rule.status != RuleStatus::NoEffect &&
            std::find(sources.begin(), sources.end(), rule.source) == sources.end())
            sources.push_back(rule.source);
    }
    for (const std::string& source : sources)
    {
        Agents fileAgents = 0;
        for (const PermissionRule& rule : combined.rules)
        {
            if (rule.source == source && rule.scope != Scope::Agent && rule.status != RuleStatus::NoEffect)
                fileAgents |= rule.appliesTo;
        }
        fileAgents &= combined.agents;
        FileDifference difference;
        difference.source = source;
        for (Agents agent : eachAgent(fileAgents))
        {
            std::vector<size_t> rules;
            for (size_t index = 0; index < combined.rules.size(); ++index)
            {
                const PermissionRule& rule = combined.rules[index];
                if (rule.source == source && rule.scope != Scope::Agent && rule.status != RuleStatus::NoEffect &&
                    (rule.appliesTo & agent) != 0)
                    rules.push_back(index);
            }
            bool grouped = false;
            for (AgentGroup& group : difference.groups)
            {
                if (group.rules == rules)
                {
                    group.agents |= agent;
                    grouped = true;
                }
            }
            if (!grouped)
                difference.groups.push_back(AgentGroup{agent, rules});
        }
        if (difference.groups.size() > 1)
            combined.fileDifferences.push_back(difference);
    }
}

void compareRules(RepoPermissions& combined, Agents configured)
{
    combined.agents = agentsOf(combined);
    if ((combined.agents & configured) != 0)
        combined.agents &= configured;
    findRestrictions(combined);
    findComparisons(combined);
    findFileDifferences(combined);
}
