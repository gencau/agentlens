import { isObject } from "../../shared/formatting.js";
import {
    DECISION_WORDS, STRICTNESS, appliesTo, groupBySource, inheritsTools, rulesAt, subjectsOfRule, toolSet,
} from "./rules.js";

export const TRUST_TEXT = "after user trusts the repo";

/** @typedef {import("./rules.js").Decision} Decision */

/** @param {import("./permission-data.js").PermissionRecords} records */
export function comparisonSections({ agents, rules, modes, hooks, servers, comparisons }) {
    const subjects = subjectRows(agents, rules, comparisons);
    /** @param {Decision} decision */
    const strict = (decision) => subjects.filter((row) => row.strictest === decision);
    const sections = [];
    function section(title, kind, rows) {
        const visible = rows.filter((row) => row.cells.size > 0);
        for (const row of visible) {
            const texts = new Set(agents.map((agent) => cellKey(row.cells.get(agent))));
            row.differs = texts.size > 1;
        }
        if (visible.length) sections.push({ title, kind, rows: visible });
    }
    section("Denied", "subject", strict("deny"));
    section("Asks first", "subject", strict("ask"));
    section("Allowed", "subject", gatherAllowed(strict("allow")));
    section("Subagents' tools", "tools", subagentToolRows(agents, rules));
    section("Skills and commands", "tools", skillToolRows(agents, rules));
    section("Hooks", "hook", recordRows(agents, hooks, hookKey, "runs this hook"));
    section("MCP servers", "server", recordRows(agents, servers, serverKey, "has this server"));
    section("Modes", "mode", recordRows(agents, modes, modeKey, "uses this setting"));
    return sections;
}

function cellKey(value) {
    return value ? value.text + (value.trust ? " " + TRUST_TEXT : "") : "";
}

// The tool a pattern names: "Read(./.env)" -> "Read", "Bash" -> "Bash"; "" for a path,
// host or command written without a tool ("~/.cache/uv", ["git","push"]).
function toolNameOf(rule) {
    const named = /^([A-Za-z_][A-Za-z0-9_.-]*)\(/.exec(rule.pattern);
    if (named) return named[1];
    const bare = subjectsOfRule(rule).includes("*") && /^[A-Za-z_][A-Za-z0-9_-]*$/.test(rule.pattern);
    return bare ? rule.pattern : "";
}

// One row per subject the server compared: what each agent decides, from the whole-agent
// rules written for it and those that cover it, and its strictest decision.
/** @param {import("./permission-data.js").Comparison[]} comparisons */
function subjectRows(agents, rules, comparisons) {
    return (Array.isArray(comparisons) ? comparisons : [])
        .filter((c) => isObject(c) && typeof c.subject === "string")
        .map((c) => ({ target: String(c.target), subject: c.subject, action: c.action, rules: rulesAt(c.rules, rules) }))
        .filter((group) => group.rules.length > 0)
        .map((group) => subjectRow(agents, group));
}

/** @param {{ rules: import("./rules.js").Rule[], target: string, subject: string, action: string }} group */
function subjectRow(agents, group) {
    const cells = new Map();
    /** @type {Decision} */
    let strictest = "allow";
    for (const agent of agents) {
        const own = group.rules.filter((r) => appliesTo(r, agent));
        if (own.length === 0) continue;
        /** @type {Decision} */
        let decision = "allow";
        for (const rule of own) {
            if (STRICTNESS[rule.decision] > STRICTNESS[decision]) decision = rule.decision;
        }
        const decided = own.filter((r) => r.decision === decision);
        cells.set(agent, { text: DECISION_WORDS[decision], decision,
                           trust: decided.every((r) => r.status === "needs_trust") });
        if (STRICTNESS[decision] > STRICTNESS[strictest]) strictest = decision;
    }
    // In the row's section (its strictest decision), a cell with that decision is a tick.
    for (const value of cells.values()) {
        if (value.decision === strictest) Object.assign(value, { text: "✓", tick: DECISION_WORDS[strictest] });
    }
    // The tool only when every rule names the same one.
    const tools = [...new Set(group.rules.map(toolNameOf))];
    return {
        tool: tools.length === 1 ? tools[0] : "",
        title: writtenAs(group.rules),
        cells,
        strictest,
        target: group.target,
        action: group.action,
        subject: group.subject,
    };
}

// "Read(./.env) in .claude/settings.json", one line per rule.
function writtenAs(rules) {
    return rules.map((r) => r.pattern + " in " + r.source).join("\n");
}

// Allowed subjects with the same target and the same cells in one row:
// "~/.cache/flox and 5 more" when Codex alone may write to six folders.
function gatherAllowed(rows) {
    const gathered = new Map();
    for (const row of rows) {
        const key = row.target + "\n" + row.action + "\n" + [...row.cells].map(([agent, value]) => agent + ":" + cellKey(value)).join();
        if (!gathered.has(key)) gathered.set(key, []);
        gathered.get(key).push(row);
    }
    return [...gathered.values()].map((group) => {
        if (group.length === 1) return group[0];
        const first = group[0];
        return { ...first, more: group.length - 1, title: group.map((row) => row.title).join("\n") };
    });
}

// One row per set of tools that subagents get. Cursor ignores the "tools" of Claude's
// subagents, so its cell says "every tool" where the others get a tick.
function subagentToolRows(agents, rules) {
    const toolRules = rules.filter((r) => r.scope === "subagent" && r.effect === "availability");
    return toolSetRows(agents, toolRules, "gets these tools", false);
}

// One row per set of rules that skills and commands give while they run: tools pre-approved,
// refused, or for a prompt file, the only tools it has.
function skillToolRows(agents, rules) {
    return toolSetRows(agents, rules.filter((r) => r.scope === "skill" || r.scope === "command"),
                       "gets these rules", true);
}

// Files with the same rules for each agent share a row: the rules most agents get, the
// files, and per agent a tick when it gets those rules, or the rules it gets instead.
// wordForTools: write "only" before a list of available tools (not needed under "Subagents' tools").
function toolSetRows(agents, scopedRules, tickMeaning, wordForTools) {
    const rows = new Map();
    for (const [source, list] of groupBySource(scopedRules.filter((r) => r.status !== "no_effect"))) {
        const sets = new Map();
        for (const agent of agents) {
            const own = list.filter((r) => appliesTo(r, agent));
            if (own.length > 0) sets.set(agent, toolSet(own, wordForTools));
        }
        if (sets.size === 0) continue;
        const main = mostCommonSet([...sets.values()]);
        const key = [...sets].map(([agent, set]) => agent + "=" + set.key).join("|") + "|" + main.key +
                    "|" + main.rules.some(inheritsTools);
        if (!rows.has(key)) rows.set(key, { main, sets, sources: [], scopes: new Set() });
        rows.get(key).sources.push(source);
        rows.get(key).scopes.add(list[0].scope);
    }
    return [...rows.values()].map(({ main, sets, sources, scopes }) => {
        const cells = new Map();
        for (const [agent, set] of sets) {
            cells.set(agent, set.key === main.key ? { text: "✓", tick: tickMeaning } : { text: set.summary });
        }
        const noun = scopes.size === 1 ? [...scopes][0] : "file";
        return { main, wordForTools, sources, noun, title: sources.join("\n"), cells };
    });
}

// The set most agents get, the first agent's if tied.
function mostCommonSet(sets) {
    const counts = new Map();
    for (const set of sets) counts.set(set.key, (counts.get(set.key) || 0) + 1);
    let best = sets[0];
    for (const set of sets) if (counts.get(set.key) > counts.get(best.key)) best = set;
    return best;
}

// Rows of hooks, MCP servers or modes: one per record, those alike in several files (by
// keyOf) sharing a row. Per agent a tick when it applies, with "after user trusts the repo"
// when it needs trust, or "turned off" for a server another file turns off.
function recordRows(agents, records, keyOf, tickMeaning) {
    const groups = new Map();
    for (const record of records.filter((r) => r.status !== "no_effect")) {
        const key = keyOf(record);
        if (!groups.has(key)) groups.set(key, []);
        groups.get(key).push(record);
    }
    return [...groups.values()].map((list) => {
        const cells = new Map();
        for (const agent of agents) {
            const own = list.filter((r) => appliesTo(r, agent));
            if (own.length === 0) continue;
            const trust = own.every((r) => r.status === "needs_trust");
            const off = own.every((r) => Array.isArray(r.disabled_for) && r.disabled_for.includes(agent));
            cells.set(agent, off ? { text: "turned off", trust: false } : { text: "✓", tick: tickMeaning, trust });
        }
        const scoped = list.filter((r) => r.scope !== "agent");
        const sources = [...new Set(scoped.map((r) => r.source))];
        return { record: list[0], sources, noun: scoped[0]?.scope, title: recordTitle(list), cells };
    });
}

// Where the records are, with their notes and what turns them off: one line each.
function recordTitle(list) {
    return list.map((r) => {
        let line = r.source;
        if (typeof r.note === "string" && r.note) line += ": " + r.note;
        const by = Array.isArray(r.disabled_by) ? r.disabled_by.filter((b) => typeof b === "string") : [];
        if (by.length > 0) line += " (turned off by " + by.join(", ") + ")";
        return line;
    }).join("\n");
}

function hookKey(hook) {
    return [hook.scope, hook.event, hook.matcher, hook.condition, hook.run].join("\n");
}

function serverKey(server) {
    return [server.scope, server.name, server.remote, server.run].join("\n");
}

function modeKey(mode) {
    return [mode.scope, mode.key, mode.value].join("\n");
}
