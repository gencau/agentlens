const assert = require("node:assert/strict");
const { test } = require("node:test");
const { readCommits, commitSelection } = require("../js/maintenance/commit-data.js");
const { codeEvolutionData } = require("../js/maintenance/code-evolution-data.js");
const { referenceData } = require("../js/maintenance/reference-data.js");
const { historyForAgent } = require("../js/maintenance/history-data.js");

test("one commit can change several files and type filters keep the full time range", () => {
    const shared = { sha: "both", date: "2026-01-04" };
    const history = readCommits({ files: {
        a: { commits: [shared, { sha: "first", date: "2026-01-01" }] },
        b: { commits: [shared], status: "interrupted" },
        c: { commits: [{ sha: "bad", date: "invalid" }] },
    } }, new Map([["a", { type: "Context" }], ["b", { type: "Rule" }]]));
    const now = Date.UTC(2026, 0, 5);
    const all = commitSelection(history, null, now);
    const rules = commitSelection(history, "Rule", now);
    assert.equal(history.interrupted, true);
    assert.equal(all.count, 2);
    assert.equal(all.changes, 3);
    assert.equal(rules.count, 1);
    assert.equal(rules.changes, 1);
    assert.deepEqual(rules.series.periods.map((p) => p.commits), [0, 0, 0, 1, 0]);
    assert.equal(all.series.periods[3].changes, 2);
    assert.equal(commitSelection(history, "Other", now).series, null);
    assert.deepEqual(history.commits[0].paths, ["a", "b"]);
});

test("code evolution separates glob scopes and keeps incomplete zero counts visible", () => {
    const older = { folder: "src", path: "src/a", last_config_change: "2026-01-01", code_commits: 9 };
    const newest = { ...older, path: "src/z", last_config_change: "2026-02-01", code_commits: 0 };
    const scoped = { ...older, path: "src/b", globs: ["src/*.js"], code_commits: 3 };
    const pending = { ...newest, path: "src/c", globs: ["src/*.cpp"], complete: false };
    const result = codeEvolutionData({ files: Object.freeze([older, newest, pending, scoped]) });
    assert.deepEqual(result.moved.map((g) => g.newest), [scoped, pending]);
    assert.equal(result.still.length, 1);
    assert.equal(result.still[0].newest, newest);
    assert.deepEqual(result.still[0].files, [older, newest]);
});

test("references prioritize missing files and keep unknown paths separate", () => {
    const moved = { text: "a", status: "moved" };
    const missing = { text: "b", status: "missing" };
    const unknown = { text: "c", status: "unknown" };
    const result = referenceData({ files: [
        { path: "a", references: [moved, moved] },
        { path: "b", references: [missing, unknown] },
        { path: "c", references: [null, unknown] },
    ] });
    assert.deepEqual(result.broken.map((entry) => entry.file.path), ["b", "a"]);
    assert.deepEqual(result.broken[0].problems, [missing]);
    assert.deepEqual(result.broken[0].unknown, [unknown]);
    assert.equal(result.broken[1].moved, 2);
    assert.deepEqual(result.others[0].unknown, [unknown]);
});

test("filtered history derives its verdict and group order from the same agent", () => {
    const changes = [{ agent: "Claude", direction: "added" }, { agent: "Codex", direction: "broader" },
                     { agent: "Claude", direction: "narrower" }];
    const selected = historyForAgent(changes, "Claude");
    assert.match(selected.verdict, /Narrower/);
    assert.deepEqual(selected.groups.map((g) => g.label), ["Less permissive", "Newly covered by a rule"]);
    assert.match(historyForAgent(changes, null).verdict, /Mixed/);
});
