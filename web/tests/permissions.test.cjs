// Run with node --test web/tests/permissions.test.cjs
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const { join } = require("node:path");
const { test } = require("node:test");
const vm = require("node:vm");

// The page registers listeners at load time. The findings themselves only need API records.
const page = { document: { getElementById: () => ({ addEventListener() {} }) } };
vm.runInNewContext(readFileSync(join(__dirname, "../js/scripts.js"), "utf8"), page);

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

test("counts subagent files per reader and preserves exclusions", () => {
    const removed = { ...empty, implicit: false, pattern: "Bash", key: "disallowedTools" };
    const rules = [inherited, removed, { ...empty, source: "empty.md" },
                   { ...inherited, source: "all.md", implicit: false },
                   { ...inherited, source: "ignored.md", status: "no_effect" }];
    const [row] = page.inheritedFindings("Claude", rules, [], new Set());
    assert.match(row.summary, /1 of 3 subagents inherits .*with exclusions/);
    assert.equal(row.evidence.length, 1);
    assert.equal(row.evidence[0].text, "except Bash");
    assert.equal(page.inheritedFindings("Claude", rules, [], new Set([inherited])).length, 0);
    assert.equal(page.inheritedFindings("Claude", [inherited, { ...removed, pattern: "*" }], [], new Set()).length, 0);
});

test("an empty tool list differs from an ignored one", () => {
    const rules = [empty, cursor];
    assert.equal(page.inheritedFindings("Claude", rules, [], new Set()).length, 0);
    const [row] = page.sharedFileFindings(agents, differences, rules);
    assert.match(row.summary, /Claude — no tools .* Cursor — inherited tools/);
    assert.match(row.evidence[1].text, /ignores Claude/);
    assert.equal(page.sharedFileFindings(["Claude"], differences, rules).length, 0);
    assert.equal(page.sharedFileFindings(agents, differences, [{ ...empty, status: "no_effect" }, cursor]).length, 0);
});

test("explicit and inherited wildcards alone make no difference to availability", () => {
    const explicit = { ...inherited, implicit: false, applies_to: ["Claude"] };
    assert.equal(page.sharedFileFindings(agents, differences, [explicit, cursor]).length, 0);
});

test("a shared skill can pre-approve the same tool but restrict another for Claude alone", () => {
    const source = ".claude/skills/release/SKILL.md";
    const readers = ["Claude", "Copilot"];
    const allowed = { source, scope: "skill", effect: "permission", decision: "allow",
                      applies_to: readers, pattern: "Bash(npm test)" };
    const refused = { ...allowed, decision: "deny", applies_to: ["Claude"], pattern: "WebFetch" };
    const groups = [{ agents: ["Claude"], rules: [0, 1] }, { agents: ["Copilot"], rules: [0] }];
    const [row] = page.sharedFileFindings(readers, [{ source, groups }], [allowed, refused]);
    assert.equal(row.subject, "release (skill)");
    assert.match(row.summary, /Claude — pre-approved .*refused WebFetch .* Copilot — pre-approved/);
    assert.equal(row.evidence.filter((e) => e.record === refused).length, 1);
});

test("subagent modes, disabled features and trust appear with inheritance", () => {
    const agent = { ...inherited, source: "test.toml", applies_to: ["Codex"], status: "needs_trust" };
    const disabled = { ...agent, decision: "deny", key: "features.shell_tool", pattern: "shell_tool" };
    const [codex] = page.inheritedFindings("Codex", [agent, disabled], [], new Set());
    assert.match(codex.evidence[0].text, /except shell_tool .* after trust/);
    const readonly = { ...cursor, key: "readonly", value: "true" };
    const [row] = page.inheritedFindings("Cursor", [cursor], [readonly], new Set());
    assert.match(row.evidence[0].text, /readonly = true/);
});

test("a missing decision is distinct from an explicit allowance", () => {
    const comparison = { differs: true, subject: "git push *", target: "shell", denied: ["Claude"],
                         allowed: [], none: ["Cursor"], rules: [0, 1] };
    const rules = [{ decision: "deny", applies_to: ["Claude"] },
                   { decision: "allow", applies_to: ["Codex"], status: "needs_trust" }];
    assert.equal(page.decisionFindings(agents, [comparison], rules).length, 0);
    const [row] = page.decisionFindings([...agents, "Codex"], [{ ...comparison, allowed: ["Codex"] }], rules);
    assert.match(row.summary, /Claude — denied .* Codex — allowed after trust .* Cursor — no rule/);
    assert.equal(row.evidence.length, 2);
});

test("only comparable decisions affect the direction of permission history", () => {
    const up = { direction: "broader" };
    const down = { direction: "narrower" };
    assert.match(page.historyVerdict([up, up, down]), /Mixed/);
    for (const direction of ["added", "removed", "changed"]) {
        const change = { direction };
        assert.equal(page.historyVerdict([change]), "Permission declarations changed");
        assert.match(page.historyVerdict([up, change]), /Broader/);
        assert.match(page.historyVerdict([down, change]), /Narrower/);
    }
    assert.match(page.historyVerdict([]), /No change/);
});

test("history puts both directions first even when coverage changes arrive first", () => {
    const trust = { direction: "narrower", subject: "playwright-cli *" };
    const rows = [{ direction: "changed" }, { direction: "removed" }, { direction: "added" }, trust];
    const groups = page.historyGroups(rows);
    assert.equal(groups[0].label, "Less permissive");
    assert.equal(groups[0].changes[0], trust);
    assert.equal(page.historyVerdict(rows), "Narrower declared access");
    const mixed = page.historyGroups([...rows, { direction: "broader" }]);
    assert.deepEqual(Array.from(mixed, (group) => group.label), [
        "More permissive", "Less permissive", "Newly covered by a rule", "No longer covered by a rule", "Other changes",
    ]);
});

test("history labels missing decisions, inheritance and trust separately", () => {
    assert.equal(page.historyDecision(null), "No rule");
    assert.equal(page.historyDecision(empty), "No tools");
    assert.equal(page.historyDecision(inherited), "Inherited tools");
    assert.equal(page.historyDecision({decision: "allow", status: "needs_trust"}), "Allowed after trust");
});
