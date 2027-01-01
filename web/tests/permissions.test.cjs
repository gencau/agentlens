// Run with node --test web/tests/permissions.test.cjs
const assert = require("node:assert/strict");
const { test } = require("node:test");
const { decisionFindings, inheritedFindings, sharedFileFindings } = require("../js/analytics/permissions/findings.js");
const { permissionData } = require("../js/analytics/permissions/permission-data.js");
const { historyDecision, historyGroups, historyVerdict } = require("../js/maintenance/history-data.js");

const agents = ["Claude", "Cursor"];
const inherited = {
    source: ".claude/agents/review.md", applies_to: agents, dialect: "Claude", scope: "subagent",
    key: "tools", effect: "availability", pattern: "*", implicit: true, decision: "allow", status: "active",
};
const empty = { ...inherited, decision: "deny", applies_to: ["Claude"] };
const cursor = { ...inherited, applies_to: ["Cursor"] };
const differences = [{
    source: inherited.source,
    groups: [{ agents: ["Claude"], rules: [0] }, { agents: ["Cursor"], rules: [1] }],
}];

test("broad restrictions have their own findings and narrower exceptions stay with the grant", () => {
    const shell = { source: "settings", scope: "agent", effect: "permission", applies_to: agents,
                    target: "shell", pattern: "Bash", subjects: ["*"], decision: "allow", status: "needs_trust" };
    const ask = { ...shell, applies_to: ["Claude"], pattern: "Bash(git *)", subjects: ["git *"],
                  decision: "ask", status: "active" };
    const narrow = { ...ask, pattern: "Bash(git push *)", subjects: ["git push *"], decision: "deny" };
    const deny = { ...ask, target: "file", action: "write", pattern: "Edit", subjects: ["*"], decision: "deny" };
    const report = permissionData({
        agents, files: [{ path: "settings" }], rules: [shell, ask, narrow, deny],
        broad_grants: [{ rule: 0, agents, exceptions: [1, 2] }],
        broad_restrictions: [{ rule: 1, agents: ["Claude"] }, { rule: 3, agents: ["Claude"] }],
    });
    const [grants, restrictions] = report.findings;
    assert.equal(grants.title, "Broad grants");
    assert.equal(restrictions.title, "Broad restrictions");
    assert.match(grants.rows[0].summary, /1 exception under Broad restrictions .* 1 narrower exception/);
    assert.deepEqual(grants.rows[0].evidence.map((entry) => entry.record), [shell, narrow]);
    assert.equal(grants.rows[1].summary, "allows all shell commands after trust");
    assert.deepEqual(restrictions.rows.map((row) => row.summary), [
        "requires approval for git with any arguments", "denies writes to any file",
    ]);
    assert.deepEqual(restrictions.rows.map((row) => row.evidence[0].record), [ask, deny]);
});

test("a standalone broad restriction preserves its agent, scope and trust condition", () => {
    const rule = { source: ".claude/skills/release/SKILL.md", scope: "skill", applies_to: agents,
                   effect: "permission", decision: "deny", status: "needs_trust", target: "mcp",
                   pattern: "mcp__github", subjects: ["github/*"] };
    const report = permissionData({
        agents, files: [{ path: rule.source }], rules: [rule],
        broad_restrictions: [{ rule: 0, agents: ["Claude"] }],
    });
    const [section] = report.findings;
    assert.equal(section.title, "Broad restrictions");
    assert.equal(section.rows.length, 1);
    assert.equal(section.rows[0].agent, "Claude");
    assert.equal(section.rows[0].summary, "denies all tools on github in skill release after trust");
});

test("counts subagent files per reader and preserves exclusions", () => {
    const removed = { ...empty, implicit: false, pattern: "Bash", key: "disallowedTools" };
    const rules = [inherited, removed, { ...empty, source: "empty.md" },
                   { ...inherited, source: "all.md", implicit: false },
                   { ...inherited, source: "ignored.md", status: "no_effect" }];
    const [row] = inheritedFindings("Claude", rules, [], new Set());
    assert.match(row.summary, /1 of 3 subagents inherits .*with exclusions/);
    assert.equal(row.evidence.length, 1);
    assert.equal(row.evidence[0].text, "except Bash");
    assert.equal(inheritedFindings("Claude", rules, [], new Set([inherited])).length, 0);
    assert.equal(inheritedFindings("Claude", [inherited, { ...removed, pattern: "*" }], [], new Set()).length, 0);
});

test("an empty tool list differs from an ignored one", () => {
    const rules = [empty, cursor];
    assert.equal(inheritedFindings("Claude", rules, [], new Set()).length, 0);
    const [row] = sharedFileFindings(agents, differences, rules);
    assert.match(row.summary, /Claude — no tools .* Cursor — inherited tools/);
    assert.match(row.evidence[1].text, /ignores Claude/);
    assert.equal(sharedFileFindings(["Claude"], differences, rules).length, 0);
    assert.equal(sharedFileFindings(agents, differences, [{ ...empty, status: "no_effect" }, cursor]).length, 0);
});

test("explicit and inherited wildcards alone make no difference to availability", () => {
    const explicit = { ...inherited, implicit: false, applies_to: ["Claude"] };
    assert.equal(sharedFileFindings(agents, differences, [explicit, cursor]).length, 0);
});

test("a shared skill can pre-approve the same tool but restrict another for Claude alone", () => {
    const source = ".claude/skills/release/SKILL.md";
    const readers = ["Claude", "Copilot"];
    const allowed = { source, scope: "skill", effect: "permission", decision: "allow",
                      applies_to: readers, pattern: "Bash(npm test)" };
    const refused = { ...allowed, decision: "deny", applies_to: ["Claude"], pattern: "WebFetch" };
    const groups = [{ agents: ["Claude"], rules: [0, 1] }, { agents: ["Copilot"], rules: [0] }];
    const [row] = sharedFileFindings(readers, [{ source, groups }], [allowed, refused]);
    assert.equal(row.subject, "release (skill)");
    assert.match(row.summary, /Claude — pre-approved .*refused WebFetch .* Copilot — pre-approved/);
    assert.equal(row.evidence.filter((e) => e.record === refused).length, 1);
});

test("subagent modes, disabled features and trust appear with inheritance", () => {
    const agent = { ...inherited, source: "test.toml", applies_to: ["Codex"], status: "needs_trust" };
    const disabled = { ...agent, decision: "deny", key: "features.shell_tool", pattern: "shell_tool" };
    const [codex] = inheritedFindings("Codex", [agent, disabled], [], new Set());
    assert.match(codex.evidence[0].text, /except shell_tool .* after trust/);
    const readonly = { ...cursor, key: "readonly", value: "true" };
    const [row] = inheritedFindings("Cursor", [cursor], [readonly], new Set());
    assert.match(row.evidence[0].text, /readonly = true/);
});

test("a missing decision is distinct from an explicit allowance", () => {
    const comparison = { differs: true, subject: "git push *", target: "shell", denied: ["Claude"],
                         allowed: [], none: ["Cursor"], rules: [0, 1] };
    const rules = [{ decision: "deny", applies_to: ["Claude"] },
                   { decision: "allow", applies_to: ["Codex"], status: "needs_trust" }];
    assert.equal(decisionFindings(agents, [comparison], rules).length, 0);
    const [row] = decisionFindings([...agents, "Codex"], [{ ...comparison, allowed: ["Codex"] }], rules);
    assert.match(row.summary, /Claude — denied .* Codex — allowed after trust .* Cursor — no rule/);
    assert.equal(row.evidence.length, 2);
});

test("only comparable decisions affect the direction of permission history", () => {
    const up = { direction: "broader" };
    const down = { direction: "narrower" };
    assert.match(historyVerdict([up, up, down]), /Mixed/);
    for (const direction of ["added", "removed", "changed"]) {
        const change = { direction };
        assert.equal(historyVerdict([change]), "Permission declarations changed");
        assert.match(historyVerdict([up, change]), /Broader/);
        assert.match(historyVerdict([down, change]), /Narrower/);
    }
    assert.match(historyVerdict([]), /No change/);
});

test("history puts both directions first even when coverage changes arrive first", () => {
    const trust = { direction: "narrower", subject: "playwright-cli *" };
    const rows = [{ direction: "changed" }, { direction: "removed" }, { direction: "added" }, trust];
    const groups = historyGroups(rows);
    assert.equal(groups[0].label, "Less permissive");
    assert.equal(groups[0].changes[0], trust);
    assert.equal(historyVerdict(rows), "Narrower declared access");
    const mixed = historyGroups([...rows, { direction: "broader" }]);
    assert.deepEqual(Array.from(mixed, (group) => group.label), [
        "More permissive", "Less permissive", "Newly covered by a rule", "No longer covered by a rule", "Other changes",
    ]);
});

test("history labels missing decisions, inheritance and trust separately", () => {
    assert.equal(historyDecision(null), "No rule");
    assert.equal(historyDecision(empty), "No tools");
    assert.equal(historyDecision(inherited), "Inherited tools");
    assert.equal(historyDecision({decision: "allow", status: "needs_trust"}), "Allowed after trust");
});

test("the matrix uses the strictest applicable decision and its trust condition", () => {
    const allow = { source: "settings", scope: "agent", effect: "permission", pattern: "Bash", subjects: ["*"],
                    applies_to: agents, decision: "allow" };
    const deny = { ...allow, applies_to: ["Claude"], decision: "deny", status: "needs_trust" };
    const report = permissionData({
        agents, files: [{ path: allow.source }], rules: [allow, deny],
        comparisons: [{ target: "shell", subject: "*", rules: [0, 1] }],
        conflicts: [{ agents: ["Claude"], stricter: 1, covered: 0 }],
    });
    const section = report.sections[0];
    assert.equal(section.title, "Denied");
    const row = section.rows[0];
    assert.equal(row.differs, true);
    assert.equal(row.cells.get("Claude").decision, "deny");
    assert.equal(row.cells.get("Claude").trust, true);
    assert.equal(row.cells.get("Cursor").decision, "allow");
    assert.equal(report.conflicts[0].covered, allow);
    assert.equal(report.conflicts[0].stricter, deny);
});

test("allowed subjects merge only when action, agent decisions and trust match", () => {
    const rules = ["a", "b", "c", "d"].map((pattern) => ({
        source: "settings", scope: "agent", effect: "permission", applies_to: agents,
        decision: "allow", pattern, status: pattern === "c" ? "needs_trust" : "active",
    }));
    const comparisons = rules.map((rule, i) => ({
        target: "file", action: i === 3 ? "read" : "write", subject: rule.pattern, rules: [i],
    }));
    const report = permissionData({ agents, files: [{ path: "settings" }], rules, comparisons });
    assert.deepEqual(report.sections[0].rows.map((row) => row.subject), ["a", "c", "d"]);
    assert.equal(report.sections[0].rows[0].more, 1);
    assert.equal(report.sections[0].rows[0].differs, false);
});

test("disabled hooks agree across findings and the matrix without changing the API reply", () => {
    const hook = Object.freeze({ source: "settings", scope: "agent", applies_to: agents,
                                event: "PreToolUse", run: "check", status: "needs_trust" });
    const mode = { source: "settings", scope: "agent", applies_to: ["Claude"], key: "disableAllHooks", value: "true" };
    const report = permissionData({
        agents, files: [{ path: "a" }, { path: "settings", unread: ["x", null] }],
        hooks: [hook], modes: [mode],
    });
    const hooks = report.sections.find((section) => section.kind === "hook");
    assert.equal(hooks.rows[0].cells.get("Claude").text, "turned off");
    assert.equal(hooks.rows[0].cells.get("Cursor").trust, true);
    const trust = report.findings.find((section) => section.title === "Requires trust");
    assert.deepEqual(trust.rows.map((row) => row.agent), ["Cursor"]);
    assert.equal(report.withProblems, 1);
    assert.deepEqual(report.files[0].unread, ["x"]);
    assert.equal(hook.disabled_for, undefined);
});
