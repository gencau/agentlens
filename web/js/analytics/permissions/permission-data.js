import { isObject } from "../../shared/formatting.js";
import { comparisonSections } from "./comparison-data.js";
import { findingSections } from "./findings.js";
import { agentNamesIn, appliesTo, recordsWith, ruleMeaning } from "./rules.js";

/**
 * /api/permissions uses indexes into rules for conflicts, broad permissions, comparisons and file differences.
 * @typedef {import("./rules.js").Declaration} Declaration
 * @typedef {Declaration & { key: string, value: string, note: string }} Mode
 * @typedef {Declaration & { event: string, matcher: string, condition: string, run: string }} Hook
 * @typedef {{ disabled_for: string[], disabled_by: string[] }} Disabled
 * @typedef {Declaration & Disabled & { name: string, remote: boolean, run: string, note: string }} Server
 * @typedef {{ target: string, subject: string, action: string, denied: string[], asked: string[],
 *             allowed: string[], none: string[], differs: boolean, rules: number[] }} Comparison
 * @typedef {{ agents: string[], rules: import("./rules.js").Rule[], modes: Mode[], hooks: Hook[],
 *             servers: Server[], comparisons: Comparison[] }} PermissionRecords
 * @typedef {{ path: string, link: string, type: string, written_for: string, read: boolean,
 *             too_large?: boolean, ok?: boolean, unread?: string[] }} PermissionFile
 * @typedef {PermissionRecords & { files: PermissionFile[], complete: boolean, conflicts_cut: boolean,
 *             conflicts: { stricter: number, covered: number, agents: string[], sole_for: string[] }[],
 *             broad_grants: { rule: number, agents: string[], exceptions: number[] }[],
 *             broad_restrictions: { rule: number, agents: string[] }[],
 *             file_differences: { source: string, groups: { agents: string[], rules: number[] }[] }[] }} Permissions
 */

/** @param {Permissions} data */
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
    if (!agents.length || !files.length) return { ...report };

    const records = { agents, rules, modes, hooks, servers, comparisons: data.comparisons };
    const conflicts = Array.isArray(data.conflicts) ? data.conflicts.filter(isObject) : [];
    return {
        ...report,
        findings: findingSections(records, conflicts, data),
        sections: comparisonSections(records),
        conflicts: conflicts.filter((c) => rules[c.stricter] !== undefined && rules[c.covered] !== undefined)
            .map((c) => ({ stricter: rules[c.stricter], covered: rules[c.covered], agents: agentNamesIn(c.agents) })),
        ignored: ignoredRecords(records),
    };
}

/** @param {PermissionFile} file */
function permissionFile(file) {
    const unread = Array.isArray(file.unread) ? file.unread.filter((line) => typeof line === "string") : [];
    const problem = file.too_large === true || file.read === false || file.ok === false || unread.length > 0;
    return { ...file, unread, problem };
}

/** @param {PermissionRecords} records */
function ignoredRecords({ rules, modes, hooks, servers }) {
    return [
        ...rules.map((r) => ({ label: ruleMeaning(r), text: r.pattern, record: r })),
        ...modes.map((m) => ({ label: "mode", text: m.key + " = " + m.value, record: m })),
        ...hooks.map((h) => ({ label: "hook", text: h.event + ": " + h.run, record: h })),
        ...servers.map((s) => ({ label: "MCP server", text: s.name, record: s })),
    ].filter((entry) => entry.record.status === "no_effect");
}
