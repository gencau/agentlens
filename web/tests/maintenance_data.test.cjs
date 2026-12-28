const assert = require("node:assert/strict");
const { test } = require("node:test");
const { readCommits, commitSelection } = require("../js/maintenance/commit-data.js");
const { jointEdits, groupPairs, pairsForSelection, MAX_FILES_PER_EDIT } = require("../js/maintenance/joint-edits-data.js");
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

test("joint edits count distinct SHAs and later edits per partner across types", () => {
    const older = { sha: "old", date: "2026-01-01" };
    const latest = { sha: "new", date: "2026-01-03" };
    const later = { sha: "solo", date: "2026-01-04" };
    const history = readCommits({ files: {
        z: { commits: [latest, older, older, { sha: "tie", date: latest.date }], complete: false },
        a: { commits: [older, latest, later], complete: true },
        b: { commits: [older, older], complete: true },
    } }, new Map([["z", { type: "Skill" }], ["a", { type: "Context" }]]));
    const { pairs } = jointEdits(history);
    assert.equal(pairs.length, 1);
    const [pair] = pairs;
    assert.equal(pair.count, 2);
    assert.equal(pair.last.sha, "new");
    assert.deepEqual(pair.first, { path: "a", type: "Context", total: 3, since: 1, complete: true });
    assert.deepEqual(pair.second, { path: "z", type: "Skill", total: 3, since: 0, complete: false });
    assert.deepEqual(pairsForSelection(pairs, "Skill", null), pairs);
    assert.deepEqual(pairsForSelection(pairs, "Context", "a"), pairs);
    assert.deepEqual(pairsForSelection(pairs, "Other", null), []);
    assert.deepEqual(pairsForSelection(pairs, null, "b"), []);
});

test("plugin-only edits stay separate while mixed pairs retain their order and filters", () => {
    const manifest = { path: "plugin.json", type: "Plugin" };
    const skill = { path: "skills/a/SKILL.md", type: "Plugin" };
    const context = { path: "AGENTS.md", type: "Context" };
    const release = { first: manifest, second: skill };
    const mixed = { first: context, second: manifest };
    const other = { first: skill, second: context };
    const pairs = [release, mixed, other];
    assert.deepEqual(groupPairs(pairs), { repository: [mixed, other], plugins: [release] });
    assert.deepEqual(groupPairs(pairsForSelection(pairs, "Plugin", manifest.path)),
                     { repository: [mixed], plugins: [release] });
    assert.deepEqual(groupPairs(pairsForSelection(pairs, "Context", null)),
                     { repository: [mixed, other], plugins: [] });
    assert.deepEqual(groupPairs([release]), { repository: [], plugins: [release] });
});

test("bulk commits stay in the chart but cannot create pairs or inflate later counts", () => {
    const commits = [{ sha: "one", date: "2026-01-01" }, { sha: "two", date: "2026-01-02" }];
    const bulk = { sha: "bulk", date: "2026-01-03" };
    const files = { a: { commits: [...commits, bulk] }, b: { commits }, c: { commits: [commits[0], bulk] } };
    for (let i = 0; i < MAX_FILES_PER_EDIT - 1; i++) files["extra" + i] = { commits: [bulk] };
    const history = readCommits({ files }, new Map());
    assert.equal(history.commits.length, 3);
    const result = jointEdits(history);
    assert.equal(result.bulk, 1);
    assert.equal(result.pairs.length, 1);
    assert.equal(result.pairs[0].first.total, 2);
    assert.equal(result.pairs[0].first.since, 0);
});

test("code evolution separates glob scopes and keeps incomplete zero counts visible", () => {
    const older = { folder: "src", path: "src/a", last_config_change: "2026-01-01", code_commits: 9 };
    const newest = { ...older, path: "src/z", last_config_change: "2026-02-01", code_commits: 0 };
    const scoped = { ...older, path: "src/b", globs: ["src/*.js"], code_commits: 3 };
    const pending = { ...newest, path: "src/c", globs: ["src/*.cpp"], complete: false };
    const result = codeEvolutionData({ files: Object.freeze([older, newest, pending, scoped]) });
    assert.deepEqual(result.moved.map((g) => g.most), [older, scoped, pending]);
    assert.equal(result.still.length, 0);
    assert.equal(result.moved[0].newest, newest);
    assert.deepEqual(result.moved[0].files, [older, newest]);
});

test("only scopes with complete zero counts for every file are collapsed", () => {
    const first = { folder: "src", path: "src/a", last_config_change: "2026-01-01", code_commits: 0 };
    const last = { ...first, path: "src/b", last_config_change: "2026-01-03" };
    assert.equal(codeEvolutionData({ files: [last, first] }).still.length, 1);
    const partial = { ...first, complete: false };
    const truncated = { ...partial, path: "src/c", cut_off: true };
    const result = codeEvolutionData({ files: [last, partial, truncated] });
    assert.equal(result.still.length, 0);
    assert.equal(result.moved[0].pending, true);
    assert.equal(result.moved[0].cutOff, true);
    assert.equal(result.moved[0].newest, last);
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

test("shared breakages group full SHAs, counting references separately from source files", () => {
    const moved = { text: "old.js", line: 4, status: "moved",
                    broken: { sha: "abcdefg1", path: "old.js", renamed_to: "new.js" } };
    const missing = { text: "gone.js", line: 8, status: "missing", broken: { sha: "abcdefg1", path: "gone.js" } };
    const separate = { ...missing, broken: { sha: "abcdefg2" } };
    const { broken, byCommit } = referenceData({ complete: false, files: [
        { path: "a", references: [moved, missing, separate, { ...separate, line: 12 }] },
        { path: "b", references: [moved, { ...missing, broken: null }, { ...missing, broken: { sha: "" } }] },
        { path: "c", references: [{ ...missing, status: "no_match" }, { ...moved, status: "unknown" },
                                 { ...missing, broken: { sha: "single" } }] },
    ] });
    assert.deepEqual(byCommit.map((g) => g.sha), ["abcdefg1", "abcdefg2"]);
    assert.deepEqual([...byCommit[0].files].sort(), ["a", "b"]);
    assert.equal(byCommit[0].references.length, 3);
    assert.equal(byCommit[1].files.size, 1);
    assert.equal(byCommit[1].references.length, 2);
    assert.equal(broken.length, 3);
});

test("filtered history derives its verdict and group order from the same agent", () => {
    const changes = [{ agent: "Claude", direction: "added" }, { agent: "Codex", direction: "broader" },
                     { agent: "Claude", direction: "narrower" }];
    const selected = historyForAgent(changes, "Claude");
    assert.match(selected.verdict, /Narrower/);
    assert.deepEqual(selected.groups.map((g) => g.label), ["Less permissive", "Newly covered by a rule"]);
    assert.match(historyForAgent(changes, null).verdict, /Mixed/);
});
