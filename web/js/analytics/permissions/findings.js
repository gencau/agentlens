import { isObject, plural } from "../../shared/formatting.js";
import {
    DECISION_WORDS, agentNamesIn, appliesTo, groupBySource, inheritsTools, recordsWith, ruleMeaning,
    rulesAt, shortFileName, subjectsOfRule, toolSet, toolWord,
} from "./rules.js";

/** @typedef {import("./permission-data.js").Permissions} Permissions */

// The part of a broad rule covered by its wildcard.
function ruleReach(rule) {
    const subjects = subjectsOfRule(rule);
    if (subjects.includes("*")) {
        if (rule.target === "file") return rule.action === "read" ? "reads of any file" :
                                           rule.action === "write" ? "writes to any file" : "access to all files";
        if (rule.action === "search") return "all web searches";
        return { shell: "all shell commands", network: "all network destinations", tool: "all tools",
                 mcp: "all MCP tools", skill: "all skills", agent: "all subagents" }[rule.target] || rule.pattern;
    }
    if (rule.target === "mcp") return "all tools on " + subjects[0].slice(0, -2);
    return subjects.map((s) => s.slice(0, -2)).join(", ") + " with any arguments";
}

function broadFinding(agent, rule, exceptions = [], broadCount = 0) {
    const scope = rule.scope === "agent" ? "" : " in " + rule.scope + " " + shortFileName(rule.source);
    const trust = rule.status === "needs_trust" ? " after trust" : "";
    const verb = { allow: "allows", ask: "requires approval for", deny: "denies" }[rule.decision];
    const summary = [verb + " " + ruleReach(rule) + scope + trust];
    if (broadCount) summary.push(plural(broadCount, "exception") + " under Broad restrictions");
    if (exceptions.length) summary.push(plural(exceptions.length, "narrower exception"));
    const evidence = [rule, ...exceptions].map((record) => ({ record, label: ruleMeaning(record) }));
    return { agent, summary: summary.join(" · "), evidence };
}

// Keep each broad restriction in its own section even when it limits several grants.
function broadFindings(agent, grants, restrictions, rules, covered) {
    const restricted = new Set();
    for (const entry of restrictions) {
        const rule = rules[entry.rule];
        if (rule && agentNamesIn(entry.agents).includes(agent)) restricted.add(rule);
    }
    const allowed = [];
    for (const grant of grants) {
        const rule = rules[grant.rule];
        if (!rule || !agentNamesIn(grant.agents).includes(agent)) continue;
        const exceptions = rulesAt(grant.exceptions, rules).filter((r) => appliesTo(r, agent) && !covered.has(r));
        const narrower = exceptions.filter((r) => !restricted.has(r));
        allowed.push(broadFinding(agent, rule, narrower, exceptions.length - narrower.length));
    }
    return { allowed, restricted: [...restricted].map((rule) => broadFinding(agent, rule)) };
}

// Count declarations once per agent. A trusted project may still have restrictions.
function trustFindings(agent, rules, modes, hooks, servers, covered) {
    const evidence = [];
    const counts = new Map();
    function add(record, label, text) {
        if (record.status !== "needs_trust" || !appliesTo(record, agent) ||
            agentNamesIn(record.disabled_for).includes(agent) || covered.has(record)) return;
        evidence.push({ record, label, text });
        counts.set(label, (counts.get(label) || 0) + 1);
    }
    for (const rule of rules) {
        if (rule.decision !== "allow") add(rule, rule.decision + " rule");
        else if (rule.key === "permissions.additionalDirectories") add(rule, "extra folder");
        else if (rule.key === "sandbox_workspace_write.writable_roots") add(rule, "writable folder");
        else if (rule.effect === "availability") add(rule, "availability rule");
        else if (rule.target === "shell") add(rule, "shell allow rule");
        else add(rule, "allow rule");
    }
    for (const hook of hooks) add(hook, "hook", hook.event + " · " + hook.run);
    for (const server of servers) {
        add(server, server.remote ? "remote MCP server" : "local MCP server", server.name);
    }
    for (const mode of modes) add(mode, "setting", mode.key + " = " + mode.value);
    if (evidence.length === 0) return [];
    const summary = [...counts].map(([word, n]) => plural(n, word)).join(" · ");
    return [{ agent, summary, evidence }];
}

// Group grants by the one rule that fully overrides each of them for this agent.
function soleFindings(agent, conflicts, rules) {
    const groups = new Map();
    for (const conflict of conflicts) {
        const grant = rules[conflict.covered];
        const restriction = rules[conflict.stricter];
        if (!restriction || !grant || grant.decision !== "allow" || grant.effect !== "permission" ||
            !agentNamesIn(conflict.sole_for).includes(agent)) continue;
        if (!groups.has(restriction)) groups.set(restriction, []);
        groups.get(restriction).push(grant);
    }
    return [...groups].map(([restriction, grants]) => {
        const files = new Set(grants.map((r) => r.source));
        const summary = restriction.pattern + " is the only rule that fully overrides " +
                        plural(grants.length, "grant") + " in " + plural(files.size, "file");
        const evidence = [restriction, ...grants].map((r) => ({ record: r, label: ruleMeaning(r) }));
        return { agent, summary, evidence };
    });
}

function inheritanceReason(rule, agent) {
    if (agent === "Cursor" && rule.dialect === "Cursor") return "uses parent tools";
    if (agent === "Cursor" && !appliesTo(rule, "Claude")) return "ignores Claude’s tool list";
    if (agent === "Codex") return "inherits session tools and approval policy";
    return "no tool list specified";
}

/**
 * @param {Permissions["rules"]} rules
 * @param {Permissions["modes"]} modes
 */
export function inheritedFindings(agent, rules, modes, covered) {
    const tools = rules.filter((r) => r.scope === "subagent" && r.effect === "availability" &&
                                      r.status !== "no_effect" && appliesTo(r, agent));
    const subagents = groupBySource(tools);
    const settings = groupBySource(modes.filter((m) => m.scope === "subagent" && m.status !== "no_effect" &&
                                                       appliesTo(m, agent)));
    const evidence = [];
    let limited = 0;
    for (const [source, list] of subagents) {
        const record = list.find(inheritsTools);
        if (!record || covered.has(record)) continue;
        const removed = list.filter((r) => r.decision === "deny").map((r) => r.pattern);
        if (removed.includes("*")) continue;
        const details = [];
        if (removed.length) {
            ++limited;
            details.push("except " + removed.join(", "));
        }
        for (const mode of settings.get(source) || []) details.push(mode.key + " = " + mode.value);
        if (record.status === "needs_trust") details.push("after trust");
        evidence.push({ record, label: inheritanceReason(record, agent), text: details.join(" · ") });
    }
    if (!evidence.length) return [];
    const count = evidence.length;
    const total = subagents.size === 1 ? "1 subagent" : count + " of " + plural(subagents.size, "subagent");
    const exclusions = count === 1 ? " with exclusions" : " · " + limited + " with exclusions";
    const summary = total + (count === 1 ? " inherits" : " inherit") + " the parent’s tools" +
                    (limited ? exclusions : "");
    return [{ agent, summary, evidence }];
}

// Compare the tool sets themselves. Different records can both mean every tool.
/**
 * @param {Permissions["file_differences"]} differences
 * @param {Permissions["rules"]} rules
 */
export function sharedFileFindings(agents, differences, rules) {
    const findings = [];
    for (const file of recordsWith(differences, "source")) {
        const sets = new Map();
        if (!Array.isArray(file.groups)) continue;
        for (const group of file.groups.filter(isObject)) {
            const readers = agentNamesIn(group.agents).filter((a) => agents.includes(a));
            const own = rulesAt(group.rules, rules).filter((r) => r.source === file.source && r.status !== "no_effect");
            if (!readers.length || !own.length) continue;
            const set = toolSet(own, true);
            if (!sets.has(set.key)) sets.set(set.key, { ...set, readers: [] });
            sets.get(set.key).readers.push(...readers);
        }
        if (sets.size < 2) continue;
        const parts = [];
        const evidence = [];
        for (const set of sets.values()) {
            const names = set.readers.join(", ");
            parts.push(names + " — " + set.summary);
            for (const record of set.rules) {
                const text = inheritsTools(record) ? inheritanceReason(record, set.readers[0]) : toolWord(record);
                const label = record.implicit ? names : names + " · " + ruleMeaning(record);
                evidence.push({ record, label, text });
            }
        }
        const subject = shortFileName(file.source) + " (" + evidence[0].record.scope + ")";
        findings.push({ subject, summary: parts.join(" · "), evidence });
    }
    return findings;
}

// A missing rule leaves the decision open. Only compare explicit decisions here.
/**
 * @param {Permissions["comparisons"]} comparisons
 * @param {Permissions["rules"]} rules
 */
export function decisionFindings(agents, comparisons, rules) {
    const findings = [];
    for (const comparison of recordsWith(comparisons, "subject")) {
        if (!comparison.differs) continue;
        const decisions = [["denied", "deny"], ["asked", "ask"], ["allowed", "allow"]];
        if (decisions.filter(([field]) => agentNamesIn(comparison[field]).length).length < 2) continue;
        const matching = rulesAt(comparison.rules, rules);
        const parts = [];
        const evidence = [];
        for (const [field, decision] of decisions) {
            const readers = agentNamesIn(comparison[field]).filter((a) => agents.includes(a));
            for (const agent of readers) {
                const own = matching.filter((r) => appliesTo(r, agent) && r.decision === decision && r.status !== "no_effect");
                if (!own.length) continue;
                const trust = own.every((r) => r.status === "needs_trust") ? " after trust" : "";
                const word = own.every((r) => r.effect === "availability") ? ruleMeaning(own[0]) : DECISION_WORDS[decision];
                parts.push(agent + " — " + word + trust);
                for (const record of own) evidence.push({ record, label: agent + " · " + ruleMeaning(record) });
            }
        }
        if (new Set(evidence.map((e) => e.record.decision)).size < 2) continue;
        const missing = agentNamesIn(comparison.none).filter((a) => agents.includes(a));
        if (missing.length) parts.push(missing.join(", ") + " — no rule");
        const kind = [comparison.target, comparison.action].filter(Boolean).join(" ");
        const subject = comparison.subject + " (" + kind + ")";
        findings.push({ subject, summary: parts.join(" · "), evidence });
    }
    return findings;
}

/**
 * @param {import("./permission-data.js").PermissionRecords} records
 * @param {Permissions["conflicts"]} conflicts
 * @param {Permissions} data
 */
export function findingSections(records, conflicts, data) {
    const { agents, rules, modes, hooks, servers, comparisons } = records;
    const grants = Array.isArray(data.broad_grants) ? data.broad_grants.filter(isObject) : [];
    const restrictions = Array.isArray(data.broad_restrictions) ? data.broad_restrictions.filter(isObject) : [];
    const broadGrants = [];
    const broadRestrictions = [];
    const inherited = [];
    const trust = [];
    for (const agent of agents) {
        const covered = new Set(conflicts.filter((c) => agentNamesIn(c.agents).includes(agent))
                                         .map((c) => rules[c.covered]));
        const broad = broadFindings(agent, grants, restrictions, rules, covered);
        broadGrants.push(...broad.allowed);
        broadRestrictions.push(...broad.restricted);
        inherited.push(...inheritedFindings(agent, rules, modes, covered));
        trust.push(...trustFindings(agent, rules, modes, hooks, servers, covered));
    }
    return [
        { title: "Broad grants", rows: broadGrants },
        { title: "Broad restrictions", rows: broadRestrictions },
        { title: "Inherited tools", rows: inherited },
        { title: "Shared files with different rules", rows: sharedFileFindings(agents, data.file_differences, rules) },
        { title: "Different decisions", rows: decisionFindings(agents, comparisons, rules) },
        { title: "Requires trust", rows: trust },
        { title: "Overridden grants", rows: agents.flatMap((a) => soleFindings(a, conflicts, rules)) },
    ].filter((section) => section.rows.length > 0);
}
