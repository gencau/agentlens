import { element, note, textButton } from "../../shared/dom.js";
import { capitalize, plural } from "../../shared/formatting.js";
import { TRUST_TEXT } from "./comparison-data.js";
import { PERMISSION_ROWS } from "./lists.js";
import { ruleMeaning, setParts, shortFileName, toolWord } from "./rules.js";

// The table: one column per agent, one row per thing the repository decides about, in
// sections (denied, asks first, allowed, subagents and skills, hooks and servers).
export function agentComparison(agents, sections) {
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

    for (const section of sections) addSection(body, agents, section);
    box.appendChild(table);

    box.appendChild(note("✓ the row applies to that agent: denied, asks first or allowed, as its section says; " +
                         "elsewhere, it gets those tools, rules, hooks, servers or settings. — nothing in the " +
                         "repository: the agent's defaults and the user's settings decide."));
    return box;
}

// Show the first rows and defer the rest until the user expands this section.
function addSection(body, agents, { title, kind, rows }) {
    const head = body.insertRow();
    head.className = "permission-section";
    const th = element("th", title);
    th.colSpan = agents.length + 1;
    th.scope = "colgroup";
    head.appendChild(th);
    for (const row of rows.slice(0, PERMISSION_ROWS)) body.appendChild(matrixRow(agents, kind, row));
    if (rows.length <= PERMISSION_ROWS) return;

    // "Show all N": a row whose button puts the other rows in its place.
    const moreRow = body.insertRow();
    const cell = moreRow.insertCell();
    cell.colSpan = agents.length + 1;
    const more = textButton("Show all " + rows.length, () => {
        for (const row of rows.slice(PERMISSION_ROWS)) body.insertBefore(matrixRow(agents, kind, row), moreRow);
        moreRow.remove();
    });
    cell.appendChild(more);
}

function matrixRow(agents, kind, row) {
    const tr = document.createElement("tr");
    if (row.differs) tr.className = "permission-differs";
    const th = document.createElement("th");
    th.scope = "row";
    const label = element("span", "", "permission-subject");
    label.append(rowLabel(kind, row));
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

function rowLabel(kind, row) {
    const label = document.createDocumentFragment();
    if (kind === "subject") {
        label.append(subjectLabel(row.target, row.subject, row.action, row.tool));
        if (row.more) label.append(element("span", "and " + row.more + " more", "permission-more-subjects"));
        return label;
    }

    if (kind === "tools") label.append(toolSetLabel(row.main, row.wordForTools));
    if (kind === "hook") label.append(hookLabel(row.record));
    if (kind === "server") label.append(serverLabel(row.record));
    if (kind === "mode") label.append(modeLabel(row.record));
    if (row.sources.length) label.append(fileNames(row.sources, row.noun));
    return label;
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

// "github  local  npx -y server-github"
function serverLabel(server) {
    const label = document.createDocumentFragment();
    label.append(element("span", server.name, "permission-event"),
                 element("span", server.remote === true ? "remote" : "local", "permission-target"));
    if (typeof server.run === "string" && server.run) label.append(element("code", server.run, "permission-pattern"));
    return label;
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
