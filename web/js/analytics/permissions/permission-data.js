import { isObject } from "../../shared/formatting.js";
import { comparisonSections } from "./comparison-data.js";
import { findingSections } from "./findings.js";
import { agentNamesIn, appliesTo, recordsWith, ruleMeaning } from "./rules.js";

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
export function permissionData(data) {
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
    const agents = agentNamesIn(data.agents);
    const files = recordsWith(data.files, "path").map(permissionFile);
    const byPath = new Map(files.map((file) => [file.path, file]));
    files.sort((a, b) => Number(b.problem) - Number(a.problem) || a.path.localeCompare(b.path));
    const report = {
        agents, files, byPath, withProblems: files.filter((file) => file.problem).length,
        incomplete: data.complete === false, cut: data.conflicts_cut === true,
    };
    if (!agents.length || !files.length) return report;

    const records = { agents, rules, modes, hooks, servers, comparisons: data.comparisons };
    const conflicts = Array.isArray(data.conflicts) ? data.conflicts.filter(isObject) : [];
    report.findings = findingSections(records, conflicts, data.broad_grants, data.file_differences);
    report.sections = comparisonSections(records);
    report.conflicts = conflicts.filter((c) => rules[c.stricter] !== undefined && rules[c.covered] !== undefined)
        .map((c) => ({ stricter: rules[c.stricter], covered: rules[c.covered], agents: agentNamesIn(c.agents) }));
    report.ignored = ignoredRecords(records);
    return report;
}

function permissionFile(file) {
    const unread = Array.isArray(file.unread) ? file.unread.filter((line) => typeof line === "string") : [];
    const problem = file.too_large === true || file.read === false || file.ok === false || unread.length > 0;
    return { ...file, unread, problem };
}

function ignoredRecords({ rules, modes, hooks, servers }) {
    return [
        ...rules.map((r) => ({ label: ruleMeaning(r), text: r.pattern, record: r })),
        ...modes.map((m) => ({ label: "mode", text: m.key + " = " + m.value, record: m })),
        ...hooks.map((h) => ({ label: "hook", text: h.event + ": " + h.run, record: h })),
        ...servers.map((s) => ({ label: "MCP server", text: s.name, record: s })),
    ].filter((entry) => entry.record.status === "no_effect");
}
