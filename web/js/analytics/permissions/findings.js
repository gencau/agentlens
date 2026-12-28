import { element, note, pathLink } from "../../shared/dom.js";
import { isObject, plural } from "../../shared/formatting.js";
import { agentList, limitedList } from "./lists.js";
import {
    DECISION_WORDS, agentNamesIn, appliesTo, groupBySource, inheritsTools, recordsWith, ruleMeaning,
    rulesAt, shortFileName, subjectsOfRule, toolSet, toolWord,
} from "./rules.js";

// A finding opens to the declarations behind it, with a link to each source.
function findingRow({ agent, subject, summary, evidence }, byPath) {
    const item = document.createElement("li");
    const details = document.createElement("details");
    const head = document.createElement("summary");
    head.append(agent ? agentList([agent]) : element("strong", subject + "  ·"), " ", summary);
    details.append(head, limitedList(evidence, ({ record, label, text }) => {
        const line = element("li", "", "permission-line reference-head");
        line.append(element("span", label, "permission-action"));
        const value = text ?? record.pattern;
        if (value) line.append(element("code", value, "permission-pattern"));
        line.append(pathLink(byPath.get(record.source) || { path: record.source }));
        return line;
    }));
    item.appendChild(details);
    return item;
}

// The grant's reach, before narrower rules are applied.
function grantReach(rule) {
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

function broadFindings(agent, grants, rules, covered) {
    const findings = [];
    for (const grant of grants) {
        const rule = rules[grant.rule];
        if (!rule || !agentNamesIn(grant.agents).includes(agent)) continue;
        const exceptions = rulesAt(grant.exceptions, rules).filter((r) => appliesTo(r, agent) && !covered.has(r));
        const scope = rule.scope === "agent" ? "" : " in " + rule.scope + " " + shortFileName(rule.source);
        const trust = rule.status === "needs_trust" ? " after trust" : "";
        const summary = ["allows " + grantReach(rule) + scope + trust];
        for (const exception of exceptions.slice(0, 2)) {
            summary.push((exception.decision === "deny" ? "denies " : "asks before ") + exception.pattern);
        }
        if (exceptions.length > 2) summary.push("+" + (exceptions.length - 2) + " more");
        const evidence = [rule, ...exceptions].map((r) => ({ record: r, label: ruleMeaning(r) }));
        findings.push({ agent, summary: summary.join(" · "), evidence });
    }
    return findings;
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

export function permissionFindings(agents, rules, modes, hooks, servers, data, byPath) {
    const box = element("section", "", "permission-findings");
    box.appendChild(element("h4", "Findings", "permission-heading"));
    const conflicts = Array.isArray(data.conflicts) ? data.conflicts.filter(isObject) : [];
    const grants = Array.isArray(data.broad_grants) ? data.broad_grants.filter(isObject) : [];
    function section(title, rows) {
        if (rows.length === 0) return;
        const part = document.createElement("div");
        part.append(element("h5", title), limitedList(rows, (row) => findingRow(row, byPath), 3));
        box.appendChild(part);
    }
    const broad = [];
    const inherited = [];
    const trust = [];
    for (const agent of agents) {
        const covered = new Set(conflicts.filter((c) => agentNamesIn(c.agents).includes(agent))
                                         .map((c) => rules[c.covered]));
        broad.push(...broadFindings(agent, grants, rules, covered));
        inherited.push(...inheritedFindings(agent, rules, modes, covered));
        trust.push(...trustFindings(agent, rules, modes, hooks, servers, covered));
    }
    section("Broad grants", broad);
    section("Inherited tools", inherited);
    section("Shared files with different rules", sharedFileFindings(agents, data.file_differences, rules));
    section("Different decisions", decisionFindings(agents, data.comparisons, rules));
    section("Requires trust", trust);
    section("Overridden grants", agents.flatMap((a) => soleFindings(a, conflicts, rules)));
    if (box.children.length === 1) {
        box.appendChild(note("No findings in the declarations compared."));
    }
    if (data.conflicts_cut) box.appendChild(note("The conflict list was cut short. Some overrides may be missing."));
    return box;
}
