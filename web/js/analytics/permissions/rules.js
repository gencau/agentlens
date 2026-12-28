import { isObject } from "../../shared/formatting.js";
import { AGENT_ORDER } from "../../shared/types.js";

// A decision as a table cell says it.
export const DECISION_WORDS = { deny: "denied", ask: "asks first", allow: "allowed" };
export const STRICTNESS = { allow: 0, ask: 1, deny: 2 };

// The objects of a list from the server that have a string field, the others skipped.
export function recordsWith(list, field) {
    return Array.isArray(list) ? list.filter((r) => isObject(r) && typeof r[field] === "string") : [];
}

export function appliesTo(record, agent) {
    return Array.isArray(record.applies_to) && record.applies_to.includes(agent);
}

// The agents of a list from the server, in AGENT_ORDER.
export function agentNamesIn(list) {
    return Array.isArray(list) ? AGENT_ORDER.filter((agent) => list.includes(agent)) : [];
}

// The rules at the indexes of a list from the server, unknown indexes skipped.
export function rulesAt(indexes, rules) {
    return Array.isArray(indexes) ? indexes.map((i) => rules[i]).filter((r) => r !== undefined) : [];
}

// A missing tool list grants the parent's available tools. An empty list grants none.
export function inheritsTools(rule) {
    return rule.scope === "subagent" && rule.key === "tools" && rule.effect === "availability" &&
           rule.implicit === true && rule.pattern === "*" && rule.decision === "allow";
}

export function subjectsOfRule(rule) {
    return Array.isArray(rule.subjects) ? rule.subjects : [];
}

// The parts of a set of rules, in the order shown, with the word before their tools.
const SET_PARTS = [
    { effect: "availability", decision: "allow", word: "only" },
    { effect: "availability", decision: "deny", word: "except" },
    { effect: "permission", decision: "allow", word: "pre-approved" },
    { effect: "permission", decision: "ask", word: "asks first" },
    { effect: "permission", decision: "deny", word: "refused" },
];

// The parts of a set that have rules: [{ part, rules }], in SET_PARTS order.
export function setParts(rules) {
    return SET_PARTS.map((part) => ({ part, rules: rules.filter((r) => r.effect === part.effect &&
                                                                      r.decision === part.decision) }))
                    .filter((entry) => entry.rules.length > 0);
}

// "every tool", "no tools" or the pattern.
export function toolWord(rule) {
    if (rule.pattern !== "*") return rule.pattern;
    if (inheritsTools(rule)) return "inherited tools";
    return rule.decision === "deny" ? "no tools" : "every tool";
}

// The rules a file gives one agent: a key to compare, a short summary, the rules.
// Read, Grep -> summary "Read, Grep"; pre-approved Bash, refused Grep -> "pre-approved Bash; refused Grep"
export function toolSet(rules, wordForTools) {
    const sorted = [...rules].sort((a, b) => a.pattern.localeCompare(b.pattern));
    const key = JSON.stringify(sorted.map((r) => [r.effect, r.decision, r.pattern]));
    const summary = setParts(sorted).map(({ part, rules: list }) => {
        const names = list.map(toolWord);
        const shown = names.length > 4 ? names.slice(0, 4).join(", ") + " +" + (names.length - 4) : names.join(", ");
        const word = part.word === "only" && !wordForTools ? "" : part.word;
        return list.every((r) => r.pattern === "*") || !word ? shown : word + " " + shown;
    }).join(" · ");
    return { key, summary, rules: sorted };
}

// A skill uses its folder name (".claude/skills/commit/SKILL.md" -> "commit"), other files their name.
export function shortFileName(source) {
    const parts = source.split("/");
    const last = parts.pop();
    if (last === "SKILL.md" && parts.length > 0) return parts.pop();
    return last.replace(/(\.agent|\.chatmode|\.prompt)?\.(md|toml)$/, "");
}

export function groupBySource(records) {
    const bySource = new Map();
    for (const record of records) {
        if (!bySource.has(record.source)) bySource.set(record.source, []);
        bySource.get(record.source).push(record);
    }
    return bySource;
}

// What a rule does: "allowed", "asks first", "refused", or for a list of tools, "available"
// and "not available".
export function ruleMeaning(rule) {
    if (rule.effect === "availability") return rule.decision === "deny" ? "not available" : "available";
    if (rule.decision === "ask") return "asks first";
    return rule.decision === "deny" ? "refused" : "allowed";
}
