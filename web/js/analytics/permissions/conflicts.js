import { element, note, pathLink } from "../../shared/dom.js";
import { capitalize, isObject } from "../../shared/formatting.js";
import { agentList, limitedList } from "./lists.js";
import { agentNamesIn, ruleMeaning } from "./rules.js";

// Rules that never apply because a stricter one covers them, or a note that there are none.
export function conflictList(conflicts, cut, rules, byPath) {
    const list = (Array.isArray(conflicts) ? conflicts : [])
        .filter((c) => isObject(c) && rules[c.stricter] !== undefined && rules[c.covered] !== undefined);
    const heading = element("h4", "Conflicts" + (list.length > 0 ? " (" + list.length + (cut ? "+" : "") + ")" : ""),
                            "permission-heading");
    if (list.length === 0) {
        return [heading, note("None: no rule is overridden by a stricter one for the same agent. Compared: shell " +
                              "commands, tools and MCP tools, and paths and hosts written the same way.")];
    }
    const items = limitedList(list, (conflict) => {
        const covered = rules[conflict.covered];
        const stricter = rules[conflict.stricter];
        const fileOf = (rule) => pathLink(byPath.get(rule.source) || { path: rule.source });
        const item = document.createElement("li");
        item.className = "permission-row";
        const line = document.createElement("div");
        line.className = "permission-line reference-head";
        line.append(element("code", covered.pattern, "permission-pattern"),
                    element("span", coveredWord(covered) + " in", "permission-action"), fileOf(covered),
                    element("span", stricter.decision === "deny" ? "but denied by" : "but asked about by",
                            "permission-action"),
                    element("code", stricter.pattern, "permission-pattern"),
                    element("span", "in", "permission-action"), fileOf(stricter),
                    agentList(agentNamesIn(conflict.agents)));
        item.appendChild(line);
        return item;
    });
    const result = [heading, note("A stricter rule wins (deny over ask over allow), so these rules never apply " +
                                  "for the agents named.")];
    result.push(items);
    if (cut) result.push(note("Only the first conflicts are listed."));
    return result;
}

// What a covered rule was meant to do: "pre-approved", "listed in tools", "allowed", "asks first".
function coveredWord(rule) {
    if (rule.effect === "availability") return "listed in tools";
    if (rule.decision === "ask") return "asks first";
    return rule.scope === "agent" ? "allowed" : "pre-approved";
}

// Settings the agents ignore in a project file, with why.
export function noEffectList(rules, modes, hooks, servers, byPath) {
    const records = [
        ...rules.map((r) => ({ label: ruleMeaning(r), text: r.pattern, record: r })),
        ...modes.map((m) => ({ label: "mode", text: m.key + " = " + m.value, record: m })),
        ...hooks.map((h) => ({ label: "hook", text: h.event + ": " + h.run, record: h })),
        ...servers.map((s) => ({ label: "MCP server", text: s.name, record: s })),
    ].filter((entry) => entry.record.status === "no_effect");
    if (records.length === 0) return [];
    return [
        element("h4", "No effect (" + records.length + ")", "permission-heading"),
        note("Declared, but the agent ignores it in a project file."),
        limitedList(records, ({ label, text, record }) => {
            const item = document.createElement("li");
            item.className = "permission-row no-effect";
            const line = document.createElement("div");
            line.className = "permission-line reference-head";
            line.append(element("span", label, "permission-label"), element("code", text, "permission-pattern"),
                        pathLink(byPath.get(record.source) || { path: record.source }),
                        agentList(agentNamesIn(record.applies_to)));
            item.appendChild(line);
            if (typeof record.note === "string" && record.note) {
                item.appendChild(element("p", capitalize(record.note) + ".", "permission-note"));
            }
            return item;
        }),
    ];
}
