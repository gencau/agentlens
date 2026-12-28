import { getJson } from "../../shared/api.js";
import { element, note, pathLink } from "../../shared/dom.js";
import { plural } from "../../shared/formatting.js";
import { lazyPanel } from "../../shared/panels.js";
import { scopeNote, typeSwatch } from "../../shared/types.js";
import { agentComparison } from "./comparison.js";
import { conflictList, noEffectList } from "./conflicts.js";
import { permissionFindings } from "./findings.js";
import { agentNamesIn, appliesTo, recordsWith } from "./rules.js";

// Reads /api/permissions, as written by agentlens_server/handlers/permissions_handler.cpp
// and agentlens_core/analytics/permissions*.cpp (to_json):
//   rules:   [{ source, dialect, applies_to, scope, key, decision, effect, target, pattern,
//               implicit, status, note, action, subjects }]
//   modes:   [{ source, dialect, applies_to, scope, key, value, status, note }]
//   hooks:   [{ source, dialect, applies_to, scope, event, matcher, condition, run, status }]
//   servers: [{ source, dialect, applies_to, scope, name, remote, run, status, note,
//               disabled_for, disabled_by }]
//   agents, conflicts: [{ stricter, covered, agents, sole_for }], conflicts_cut,
//   broad_grants: [{ rule, agents, exceptions }],
//   comparisons: [{ target, subject, action, denied, asked, allowed, none, differs, rules }],
//   file_differences: [{ source, groups: [{ agents, rules }] }]   (rules: indexes in rules)
//   files:   [{ path, link, type, written_for, read, too_large, ok, unread }]
//   files_read, complete
// Findings, what each agent may do, conflicts and what has no effect.
// Fetched the first time the Permissions tab shows, once per analysis.

export function permissionsPanel({ repo, query }) {
    return lazyPanel("permissions", "Reading the permission files of " + repo + "…",
        (signal) => getJson("/api/permissions?" + query, signal), permissionsContent);
}

// The scope callout, a caution, findings, the comparison of agents, conflicts, what has no effect,
// then the files read.
function permissionsContent(data) {
    const rules = recordsWith(data.rules, "pattern");
    const modes = recordsWith(data.modes, "key");
    const hooksOff = modes.filter((m) => m.scope === "agent" && m.key === "disableAllHooks" &&
                                         m.value === "true" && m.status !== "no_effect");
    const hooks = recordsWith(data.hooks, "event").map((hook) => {
        const off = hooksOff.filter((m) => agentNamesIn(hook.applies_to).some((a) => appliesTo(m, a)));
        return { ...hook, disabled_for: off.flatMap((m) => m.applies_to),
                 disabled_by: off.map((m) => m.source + " disableAllHooks") };
    });
    const servers = recordsWith(data.servers, "name");
    const files = recordsWith(data.files, "path");
    const content = [
        scopeNote(["Command", "Subagent", "Skill", "Settings", "Hook", "MCP"],
                  "Context files and rules hold instructions, not permissions."),
        note("What the repository declares. User and managed settings, command-line flags and each " +
             "user's trust choice can add to it or override it."),
    ];
    if (files.length === 0) {
        content.push(note("No settings, subagent, skill, command, hook or MCP file to read."));
        return content;
    }
    if (data.complete === false) content.push(note("Some files couldn't be read. Reload to try again."));

    const agents = agentNamesIn(data.agents);
    if (agents.length === 0) {
        content.push(note("None of these files declares a permission, a mode, a hook or an MCP server."));
    } else {
        const byPath = new Map(files.map((f) => [f.path, f]));
        content.push(permissionFindings(agents, rules, modes, hooks, servers, data, byPath),
                     agentComparison(agents, rules, modes, hooks, servers, data.comparisons),
                     ...conflictList(data.conflicts, data.conflicts_cut === true, rules, byPath),
                     ...noEffectList(rules, modes, hooks, servers, byPath));
    }
    content.push(permissionFiles(files));
    return content;
}

function permissionBadge(label, className, hint) {
    const badge = element("span", label, "permission-badge " + className);
    if (hint) badge.title = hint;
    return badge;
}

// Closed: every file read, those with a problem first (too large, not valid, statements
// not read), each with its type.
function permissionFiles(files) {
    const unreadOf = (f) => (Array.isArray(f.unread) ? f.unread.filter((u) => typeof u === "string") : []);
    const problem = (f) => f.too_large === true || f.read === false || f.ok === false || unreadOf(f).length > 0;
    const sorted = [...files].sort((a, b) => Number(problem(b)) - Number(problem(a)) || a.path.localeCompare(b.path));
    const withProblems = files.filter(problem).length;

    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of sorted) {
        const item = document.createElement("li");
        const head = document.createElement("div");
        head.className = "reference-row reference-head";
        head.appendChild(pathLink(file));
        if (typeof file.type === "string") {
            const type = element("span", "", "mirror-detail");
            type.append(typeSwatch(file.type), file.type);
            head.appendChild(type);
        }
        if (file.too_large === true) head.appendChild(permissionBadge("too large", "off", "Larger than 256 KiB: not read."));
        else if (file.read === false) head.appendChild(permissionBadge("couldn't be read", "off", "GitHub didn't send it."));
        else if (file.ok === false) head.appendChild(permissionBadge("not valid", "off", "Not valid in its format."));
        item.appendChild(head);

        const unread = unreadOf(file);
        if (unread.length > 0) {
            const details = document.createElement("details");
            details.className = "chart-data reference-all";
            details.appendChild(element("summary", plural(unread.length, "statement") + " not read"));
            const lines = document.createElement("ul");
            lines.className = "reference-list";
            for (const entry of unread) lines.appendChild(element("li", entry, "permission-note"));
            details.appendChild(lines);
            item.appendChild(details);
        }
        list.appendChild(item);
    }

    const group = document.createElement("details");
    group.className = "chart-data";
    group.append(element("summary", plural(files.length, "file") + " read" +
                                    (withProblems > 0 ? " · " + withProblems + " with a problem" : "")), list);
    return group;
}
