#include "permission_history.h"

#include <algorithm>
#include <set>
#include <tuple>

using nlohmann::json;

namespace
{
    // An empty source denotes a whole-agent rule, which can move between files.
    struct Subject
    {
        Scope scope;
        std::string source;
        Target target;
        std::string action;
        std::string value;

        bool operator<(const Subject& other) const
        {
            return std::tie(scope, source, target, action, value) <
                   std::tie(other.scope, other.source, other.target, other.action, other.value);
        }
    };

    struct Rules
    {
        std::vector<const PermissionRule*> entries;
        std::set<std::string> sources;
    };

    // Split a general file or network rule into its two actions for both snapshots.
    static Rules subjectsFor(const RepoPermissions& repo, Agents agent, std::set<Subject>& subjects)
    {
        Rules rules;
        if (!(repo.agents & agent))
            return rules;
        for (const PermissionRule& rule : repo.rules)
        {
            if (!(rule.appliesTo & agent) || rule.status == RuleStatus::NoEffect || rule.subject.values.empty())
                continue;
            rules.entries.push_back(&rule);
            rules.sources.insert(rule.source);
            std::vector<std::string> actions{rule.subject.action};
            if (rule.subject.action.empty() && rule.target == Target::File)
                actions = {"read", "write"};
            if (rule.subject.action.empty() && rule.target == Target::Network)
                actions = {"fetch", "search"};
            for (const std::string& action : actions)
            {
                for (const std::string& value : rule.subject.values)
                    subjects.insert({rule.scope, rule.scope == Scope::Agent ? "" : rule.source, rule.target, action, value});
            }
        }
        return rules;
    }

    static int strictness(Decision decision)
    {
        if (decision == Decision::Deny)
            return 2;
        return decision == Decision::Ask ? 1 : 0;
    }

    // Include whole-agent restrictions in each scoped decision.
    static const PermissionRule* winner(const Rules& rules, const Subject& subject)
    {
        PermissionRule probe;
        probe.target = subject.target;
        probe.subject = {subject.action, {subject.value}};
        const PermissionRule* best = nullptr;
        for (const PermissionRule* rule : rules.entries)
        {
            if (rule->scope != Scope::Agent && (rule->scope != subject.scope || rule->source != subject.source))
                continue;
            if (subject.scope == Scope::Subagent && rule->scope == Scope::Agent && rule->decision != Decision::Deny)
                continue;
            if (!subjectCovers(*rule, probe))
                continue;
            if (!best || strictness(rule->decision) > strictness(best->decision) ||
                (rule->decision == best->decision && rule->status == RuleStatus::Active &&
                 best->status == RuleStatus::NeedsTrust))
                best = rule;
        }
        return best;
    }

    // When a subagent switches between a tool list and inheritance, show the old list.
    static json evidence(const PermissionRule* rule, const Rules& rules, const Subject& subject)
    {
        if (!rule && subject.scope == Scope::Subagent && subject.target == Target::Tool && subject.value == "*")
        {
            std::string listed;
            for (const PermissionRule* entry : rules.entries)
            {
                if (entry->source == subject.source && entry->key == "tools" && entry->decision == Decision::Allow)
                    listed += (listed.empty() ? "" : ", ") + entry->pattern;
            }
            if (!listed.empty())
                return json{{"source", subject.source}, {"pattern", listed}, {"decision", "listed"},
                            {"effect", "availability"}};
        }
        if (!rule)
            return nullptr;
        return json{{"source", rule->source}, {"pattern", rule->pattern}, {"decision", toString(rule->decision)},
                    {"effect", toString(rule->effect)}, {"status", toString(rule->status)}, {"implicit", rule->implicit}};
    }

    // Compare two declarations. A finite tool list falls between all tools and no tools.
    static std::string compareDecisions(const PermissionRule* oldRule, const PermissionRule* newRule)
    {
        const int oldRank = oldRule ? strictness(oldRule->decision) : 1;
        const int newRank = newRule ? strictness(newRule->decision) : 1;
        return oldRank > newRank ? "broader" : "narrower";
    }

    // A trust condition limits when the grant or restriction applies.
    static std::string trustDirection(const PermissionRule& current)
    {
        if (current.decision == Decision::Ask)
            return "changed";
        const bool needsTrust = current.status == RuleStatus::NeedsTrust;
        if (current.decision == Decision::Allow)
            return needsTrust ? "narrower" : "broader";
        return needsTrust ? "broader" : "narrower";
    }
}

static bool earlier(const GitHubCommit& a, const GitHubCommit& b)
{
    return std::tie(a.date, a.sha) < std::tie(b.date, b.sha);
}

std::vector<GitHubCommit> permissionRevisions(const ConfigFileCollection& files,
                                             const CommitCollection& history, const std::string& head)
{
    std::vector<GitHubCommit> revisions;
    std::set<std::string> seen;
    for (const ConfigFile& file : files.getConfigs())
    {
        if (!mayDeclarePermissions(file))
            continue;
        const auto found = history.getFiles().find(file.getPath().generic_string());
        if (found == history.getFiles().end())
            continue;
        for (const GitHubCommit& commit : found->second.commits)
        {
            if (commit.sha != head && seen.insert(commit.sha).second)
                revisions.push_back(commit);
        }
    }
    std::sort(revisions.begin(), revisions.end(), earlier);
    return revisions;
}

json permissionChanges(const RepoPermissions& before, const RepoPermissions& after)
{
    json changes = json::array();
    for (const auto name : agentNames(before.agents | after.agents))
    {
        const Agents agent = *agentFromString(name);
        std::set<Subject> subjects;
        const Rules oldRules = subjectsFor(before, agent, subjects);
        const Rules newRules = subjectsFor(after, agent, subjects);
        for (const Subject& subject : subjects)
        {
            const PermissionRule* oldRule = winner(oldRules, subject);
            const PermissionRule* newRule = winner(newRules, subject);
            if (!oldRule && !newRule)
                continue;
            if (oldRule && newRule && oldRule->decision == newRule->decision &&
                oldRule->effect == newRule->effect && oldRule->status == newRule->status)
                continue;
            const bool sameAgent = (before.agents & after.agents & agent) != 0;
            const bool sameScope = subject.scope == Scope::Agent ||
                                   (oldRules.sources.count(subject.source) && newRules.sources.count(subject.source));
            // A tool excluded by name and then omitted from a finite tool list stays unavailable.
            if (sameScope && subject.scope == Scope::Subagent && !(subject.target == Target::Tool && subject.value == "*") &&
                ((!newRule && oldRule->decision == Decision::Deny) || (!oldRule && newRule->decision == Decision::Deny)))
                continue;
            const json previous = evidence(oldRule, oldRules, subject);
            const json current = evidence(newRule, newRules, subject);
            std::string direction = "changed";
            std::string reason;
            if (!sameAgent)
                reason = "Agent compared at only one commit";
            else if (!sameScope)
                reason = "Scoped rules found at only one commit";

            if (previous.is_null())
                direction = "added";
            else if (current.is_null())
                direction = "removed";
            else if (oldRule && newRule && oldRule->effect != newRule->effect)
                reason = "Tool availability and approval are different decisions";
            else if (oldRule && newRule && oldRule->decision == newRule->decision)
            {
                direction = trustDirection(*newRule);
                if (!reason.empty())
                    reason += ". ";
                reason += newRule->status == RuleStatus::NeedsTrust
                    ? "The rule now applies only after the user trusts the folder"
                    : "The rule now applies without requiring folder trust";
            }
            else if (sameAgent && sameScope)
                direction = compareDecisions(oldRule, newRule);
            changes.push_back({{"agent", name}, {"scope", toString(subject.scope)}, {"source", subject.source},
                               {"target", toString(subject.target)}, {"action", subject.action}, {"subject", subject.value},
                               {"before", previous}, {"after", current}, {"reason", reason}, {"direction", direction}});
        }
    }
    return changes;
}
