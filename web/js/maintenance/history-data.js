import { ruleMeaning } from "../analytics/permissions/rules.js";
import { AGENT_ORDER } from "../shared/files.js";
import { capitalize } from "../shared/formatting.js";

// Display comparable decisions first, including after filtering.
const CHANGE_LABELS = {
    broader: "More permissive",
    narrower: "Less permissive",
    added: "Newly covered by a rule",
    removed: "No longer covered by a rule",
    changed: "Other changes",
};

/**
 * @typedef {keyof typeof CHANGE_LABELS} Direction
 * @typedef {Pick<import("../analytics/permissions/rules.js").Rule,
 *             "source" | "pattern" | "decision" | "effect" | "status" | "implicit">} RuleEvidence
 * @typedef {RuleEvidence | { source: string, pattern: string, decision: "listed", effect: "availability" } | null} Evidence
 * @typedef {{ agent: string, direction: Direction, subject: string, target: string, action: string,
 *             source: string, scope: string, reason: string, before: Evidence, after: Evidence }} PermissionChange
 */

/** @param {{ agent: string }[]} changes */
export function historyAgents(changes) {
    const agents = new Set(changes.map((change) => change.agent));
    return AGENT_ORDER.filter((agent) => agents.has(agent));
}

/**
 * @param {PermissionChange[]} changes
 * @param {string | null} agent
 */
export function historyForAgent(changes, agent) {
    const rows = agent ? changes.filter((change) => change.agent === agent) : changes;
    return { verdict: historyVerdict(rows), groups: historyGroups(rows) };
}

/** @param {{ direction: Direction }[]} changes */
export function historyVerdict(changes) {
    const broader = changes.some((c) => c.direction === "broader");
    const narrower = changes.some((c) => c.direction === "narrower");
    if (broader && narrower) return "Mixed changes to declared access";
    if (broader) return "Broader declared access";
    if (narrower) return "Narrower declared access";
    return changes.length ? "Permission declarations changed" : "No change in comparable permissions";
}

/**
 * @template {{ direction: Direction }} T
 * @param {T[]} rows
 */
export function historyGroups(rows) {
    /** @type {{ label: string, changes: T[] }[]} */
    const groups = [];
    for (const [direction, label] of Object.entries(CHANGE_LABELS)) {
        const changes = rows.filter((c) => c.direction === direction);
        if (changes.length) groups.push({ label, changes });
    }
    return groups;
}

/** @param {Evidence} record */
export function historyDecision(record) {
    if (!record) return "No rule";
    if (record.decision === "listed") return "Only " + record.pattern;
    const trust = record.status === "needs_trust" ? " after trust" : "";
    if (record.effect === "availability" && record.pattern === "*") {
        return (record.decision === "deny" ? "No tools" : record.implicit ? "Inherited tools" : "All tools") + trust;
    }
    return capitalize(ruleMeaning(record)) + trust;
}
