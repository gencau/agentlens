import { element, note, textButton } from "../../shared/dom.js";
import { capitalize, isObject, plural } from "../../shared/formatting.js";
import { PERMISSION_ROWS } from "./lists.js";
import {
    DECISION_WORDS, STRICTNESS, appliesTo, groupBySource, inheritsTools, ruleMeaning, rulesAt, setParts,
    shortFileName, subjectsOfRule, toolSet, toolWord,
} from "./rules.js";

const TRUST_TEXT = "after user trusts the repo";

// The table: one column per agent, one row per thing the repository decides about, in
// sections (denied, asks first, allowed, subagents and skills, hooks and servers).
export function agentComparison(agents, rules, modes, hooks, servers, comparisons) {
    const box = document.createElement("div");
    box.className = "permission-comparison";
    box.appendChild(element("h4", "What each agent may do", "permission-heading"));
    if (agents.length > 1) {
        const legend = element("p", "", "analytics-note");
        const sample = element("span", "", "permission-differs-sample");
        sample.setAttribute("aria-hidden", "true");
        legend.append(sample, "Rows with a yellow bar on the left indicate a difference between agents.");
        box.appendChild(legend);
    }

    const table = document.createElement("table");
    table.className = "stats-table permission-matrix";
    const head = table.createTHead().insertRow();
    for (const text of ["", ...agents]) {
        const th = element("th", text);
        th.scope = "col";
        head.appendChild(th);
    }
    const body = table.createTBody();

    const subjects = subjectRows(agents, rules, comparisons);
    const strict = (decision) => subjects.filter((row) => row.strictest === decision);
    addSection(body, agents, "Denied", strict("deny"));
    addSection(body, agents, "Asks first", strict("ask"));
    addSection(body, agents, "Allowed", gatherAllowed(strict("allow")));
    addSection(body, agents, "Subagents' tools", subagentToolRows(agents, rules));
    addSection(body, agents, "Skills and commands", skillToolRows(agents, rules));
    addSection(body, agents, "Hooks", recordRows(agents, hooks, hookKey, hookLabel, "runs this hook"));
    addSection(body, agents, "MCP servers", recordRows(agents, servers, serverKey, serverLabel, "has this server"));
    addSection(body, agents, "Modes", recordRows(agents, modes, modeKey, modeLabel, "uses this setting"));
    box.appendChild(table);

    box.appendChild(note("✓ the row applies to that agent: denied, asks first or allowed, as its section says; " +
                         "elsewhere, it gets those tools, rules, hooks, servers or settings. — nothing in the " +
                         "repository: the agent's defaults and the user's settings decide."));
    return box;
}

// A section's heading row, then its rows; nothing if it has none. A row with no cell (it
// only applies to agents the repository has no files for) is left out.
function addSection(body, agents, title, allRows) {
    const rows = allRows.filter((row) => row.cells.size > 0);
    if (rows.length === 0) return;
    const head = body.insertRow();
    head.className = "permission-section";
    const th = element("th", title);
    th.colSpan = agents.length + 1;
    th.scope = "colgroup";
    head.appendChild(th);
    for (const row of rows.slice(0, PERMISSION_ROWS)) body.appendChild(matrixRow(agents, row));
    if (rows.length <= PERMISSION_ROWS) return;

    // "Show all N": a row whose button puts the other rows in its place.
    const moreRow = body.insertRow();
    const cell = moreRow.insertCell();
    cell.colSpan = agents.length + 1;
    const more = textButton("Show all " + rows.length, () => {
        for (const row of rows.slice(PERMISSION_ROWS)) body.insertBefore(matrixRow(agents, row), moreRow);
        moreRow.remove();
    });
    cell.appendChild(more);
}

// row: { label: node, title, cells: Map agent -> { text, trust, tick } }. A cell with tick
// (what the tick means, read out: "denied") shows a tick instead of its text.
function matrixRow(agents, row) {
    const tr = document.createElement("tr");
    const texts = new Set(agents.map((agent) => cellKey(row.cells.get(agent))));
    if (texts.size > 1) tr.className = "permission-differs";
    const th = document.createElement("th");
    th.scope = "row";
    const label = element("span", "", "permission-subject");
    label.append(row.label);
    th.appendChild(label);
    if (row.title) th.title = row.title;
    tr.appendChild(th);
    for (const agent of agents) {
        const value = row.cells.get(agent);
        const td = document.createElement("td");
        if (!value) {
            const none = element("span", "—", "permission-none");
            none.title = "No rule in the repository";
            td.append(none);
        } else {
            if (value.tick) td.append(tickMark(value.tick));
            else td.append(value.text);
            if (value.trust) td.append(element("span", TRUST_TEXT, "permission-trust"));
        }
        tr.appendChild(td);
    }
    return tr;
}

// "✓", read out as what it means: "denied", "gets these tools".
function tickMark(meaning) {
    const tick = element("span", "✓", "permission-tick");
    tick.setAttribute("role", "img");
    tick.setAttribute("aria-label", meaning);
    tick.title = capitalize(meaning);
    return tick;
}

function cellKey(value) {
    return value ? value.text + (value.trust ? " " + TRUST_TEXT : "") : "";
}

// "tool  subject  target", e.g. "Read  .env  file", or without a tool "~/.cache/uv  file
// write access". A tool on its own ("Bash", subject "*") shows only the tool.
function subjectLabel(target, subject, action, tool) {
    const label = document.createDocumentFragment();
    if (tool) label.append(element("code", tool, "permission-pattern"));
    if (!tool || subject !== "*") {
        label.append(element("code", subject === "*" ? "everything" : subject, "permission-pattern"));
    }
    label.append(element("span", target, "permission-target"));
    if (!tool && action) label.append(element("span", target === "file" ? action + " access" : action, "permission-action"));
    return label;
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
function subjectRows(agents, rules, comparisons) {
    return (Array.isArray(comparisons) ? comparisons : [])
        .filter((c) => isObject(c) && typeof c.subject === "string")
        .map((c) => ({ target: String(c.target), subject: c.subject, action: c.action, rules: rulesAt(c.rules, rules) }))
        .filter((group) => group.rules.length > 0)
        .map((group) => subjectRow(agents, group));
}

function subjectRow(agents, group) {
    const cells = new Map();
    let strictest = "allow";
    for (const agent of agents) {
        const own = group.rules.filter((r) => appliesTo(r, agent));
        if (own.length === 0) continue;
        const decision = own.reduce((d, r) => (STRICTNESS[r.decision] > STRICTNESS[d] ? r.decision : d), "allow");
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
        label: subjectLabel(group.target, group.subject, group.action,
                            tools.length === 1 ? tools[0] : ""),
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
        const label = document.createDocumentFragment();
        label.append(first.label, element("span", "and " + (group.length - 1) + " more", "permission-more-subjects"));
        return { ...first, label, title: group.map((row) => row.title).join("\n") };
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
        const label = document.createDocumentFragment();
        label.append(toolSetLabel(main, wordForTools),
                     fileNames(sources, scopes.size === 1 ? [...scopes][0] : "file"));
        return { label, title: sources.join("\n"), cells };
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

// The rules of a set as tool chips, each part after its word: "pre-approved  Bash  Read
// refused  Grep"; "inherited tools".
function toolSetLabel(set, wordForTools) {
    const label = document.createDocumentFragment();
    for (const { part, rules } of setParts(set.rules)) {
        const onlyEvery = rules.every((r) => r.pattern === "*");
        if (!onlyEvery && (part.word !== "only" || wordForTools)) {
            label.appendChild(element("span", part.word, "permission-action"));
        }
        for (const rule of rules) label.appendChild(rule.pattern === "*" ? rulePart(rule)
                                                       : element("code", rule.pattern, "permission-pattern"));
    }
    return label;
}

// "2 subagents: access-control, resource-duplication", at most three names.
function fileNames(sources, noun) {
    const names = sources.map(shortFileName);
    const shown = names.length > 3 ? names.slice(0, 3).join(", ") + " +" + (names.length - 3) : names.join(", ");
    return element("span", plural(sources.length, noun) + ": " + shown, "permission-more-subjects");
}

// Rows of hooks, MCP servers or modes: one per record, those alike in several files (by
// keyOf) sharing a row. Per agent a tick when it applies, with "after user trusts the repo"
// when it needs trust, or "turned off" for a server another file turns off.
function recordRows(agents, records, keyOf, labelOf, tickMeaning) {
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
        const label = document.createDocumentFragment();
        label.append(labelOf(list[0]));
        const scoped = [...new Set(list.filter((r) => r.scope !== "agent").map((r) => r.source))];
        if (scoped.length > 0) label.append(fileNames(scoped, list.find((r) => r.scope !== "agent").scope));
        return { label, title: recordTitle(list), cells };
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

// "PreToolUse  Bash  if Bash(git *)  runs  scripts/guard.sh"; "every tool" without a matcher.
function hookLabel(hook) {
    const label = document.createDocumentFragment();
    label.append(element("span", hook.event, "permission-event"),
                 hook.matcher ? element("code", hook.matcher, "permission-pattern")
                              : element("span", "every tool", "permission-action"));
    if (hook.condition) label.append(element("span", "if", "permission-action"),
                                     element("code", hook.condition, "permission-pattern"));
    if (typeof hook.run === "string" && hook.run) {
        label.append(element("span", "runs", "permission-action"), element("code", hook.run, "permission-pattern"));
    }
    return label;
}

function serverKey(server) {
    return [server.scope, server.name, server.remote, server.run].join("\n");
}

// "github  local  npx -y server-github"
function serverLabel(server) {
    const label = document.createDocumentFragment();
    label.append(element("span", server.name, "permission-event"),
                 element("span", server.remote === true ? "remote" : "local", "permission-target"));
    if (typeof server.run === "string" && server.run) label.append(element("code", server.run, "permission-pattern"));
    return label;
}

function modeKey(mode) {
    return [mode.scope, mode.key, mode.value].join("\n");
}

// "sandbox_workspace_write.network_access = false"
function modeLabel(mode) {
    return element("code", mode.key + " = " + (typeof mode.value === "string" ? mode.value : ""), "permission-pattern");
}

// A rule within a list: "tools Read", "inherited tools", "refused Bash".
function rulePart(rule) {
    const part = document.createElement("span");
    part.className = "permission-part";
    if (rule.effect !== "availability" || (rule.decision !== "allow" && rule.pattern !== "*")) {
        part.appendChild(element("span", ruleMeaning(rule), "permission-action"));
    }
    if (rule.pattern === "*") part.appendChild(element("span", toolWord(rule), "permission-every"));
    else part.appendChild(element("code", rule.pattern, "permission-pattern"));
    if (rule.implicit && rule.note) part.title = capitalize(rule.note) + ".";
    return part;
}
