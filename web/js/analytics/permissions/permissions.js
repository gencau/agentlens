import { getJson } from "../../shared/api.js";
import { element, note, pathLink } from "../../shared/dom.js";
import { plural } from "../../shared/formatting.js";
import { lazyPanel } from "../../shared/panels.js";
import { scopeNote, typeSwatch } from "../../shared/types.js";
import { agentComparison } from "./comparison.js";
import { conflictList, noEffectList } from "./conflicts.js";
import { agentList, limitedList } from "./lists.js";
import { permissionData } from "./permission-data.js";

export function permissionsPanel({ repo, query }) {
    return lazyPanel("permissions", "Reading the permission files of " + repo + "…",
        (signal) => getJson("/api/permissions?" + query, signal), (data) => permissionsContent(permissionData(data)));
}

// The scope callout, a caution, findings, the comparison of agents, conflicts, what has no effect,
// then the files read.
/** @param {ReturnType<typeof permissionData>} report */
function permissionsContent(report) {
    const { agents, files, byPath, cut } = report;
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
    if (report.incomplete) content.push(note("Some files couldn't be read. Reload to try again."));

    if (!("findings" in report)) {
        content.push(note("None of these files declares a permission, a mode, a hook or an MCP server."));
    } else {
        content.push(permissionFindings(report.findings, cut, byPath),
                     agentComparison(agents, report.sections),
                     ...conflictList(report.conflicts, cut, byPath),
                     ...noEffectList(report.ignored, byPath));
    }
    content.push(permissionFiles(files, report.withProblems));
    return content;
}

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

function permissionFindings(sections, cut, byPath) {
    const box = element("section", "", "permission-findings");
    box.appendChild(element("h4", "Findings", "permission-heading"));
    for (const { title, rows } of sections) {
        const part = document.createElement("div");
        part.append(element("h5", title), limitedList(rows, (row) => findingRow(row, byPath), 3));
        box.appendChild(part);
    }
    if (!sections.length) box.appendChild(note("No findings in the declarations compared."));
    if (cut) box.appendChild(note("The conflict list was cut short. Some overrides may be missing."));
    return box;
}

function permissionBadge(label, className, hint) {
    const badge = element("span", label, "permission-badge " + className);
    if (hint) badge.title = hint;
    return badge;
}

// Closed: every file read, those with a problem first (too large, not valid, statements
// not read), each with its type.
function permissionFiles(files, withProblems) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of files) {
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

        const { unread } = file;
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
