const assert = require("node:assert/strict");
const { test } = require("node:test");
const { agentFiles } = require("../js/shared/files.js");
const { overviewData } = require("../js/analytics/overview-data.js");
const { timelineData } = require("../js/analytics/timeline-data.js");
const { topicData } = require("../js/analytics/topic-data.js");

test("agent totals distinguish ownership from readership and keep ties in agent order", () => {
    const standard = { path: "AGENTS.md", read_by: ["Claude", "Codex", "Cursor"] };
    const files = [
        standard,
        { path: "codex.toml", written_for: ["Codex"], read_by: ["Codex"] },
        { path: "CLAUDE.md", written_for: ["Claude"], read_by: ["Claude", "Cursor", "Codex"] },
    ];
    const { agents } = agentFiles(files);
    assert.deepEqual(agents.map((a) => [a.agent, a.loads]), [["Claude", 2], ["Codex", 3]]);
    assert.deepEqual(agents[1].sharedFiles, [standard, files[2]]);
    assert.deepEqual(agentFiles([standard]), { agents: [], standard: [standard] });
});

test("overview orders by frequency without changing tile order or input files", () => {
    const files = Object.freeze([
        { type: "Skill", path: "z", size: 1 },
        { type: "Skill", path: "a", size: 2 },
        { type: "Command", path: "c", size: 4 },
        { type: "Context", path: "b", size: 8 },
    ]);
    const overview = overviewData({ size_by_type: { Skill: { total_size: 3 } } }, files);
    assert.deepEqual(overview.byCount.map((row) => row.type), ["Skill", "Context", "Command"]);
    assert.deepEqual(overview.tiles.map((tile) => tile.type), ["Context", "Command", "Skill"]);
    assert.deepEqual(overview.tiles[2].files.map((f) => f.path), ["a", "z"]);
    assert.equal(overview.byCount[0].bytes, 3);
    assert.equal(overview.byCount[1].bytes, undefined);
    assert.equal(overview.tiles[0].stats.size, undefined);
});

test("size bins skip symlinks, depth bins include them and fold the tail", () => {
    const overview = overviewData({ size: {}, location: {} }, [
        { path: "empty", size: 0 },
        { path: "a/b", size: 1048576 },
        { path: "a/b/c/d/e/f/g/h/i", size: 10, symlink: true },
    ]);
    assert.equal(overview.sizeBins.edges[0], "0 B");
    assert.equal(overview.sizeBins.edges.length, overview.sizeBins.bins.length + 1);
    assert.ok(overview.sizeBins.bins.length <= 8);
    assert.equal(overview.sizeBins.bins.reduce((n, bin) => n + bin.count, 0), 2);
    assert.equal(overview.depthBins.bins.at(-1).tick, "7+");
    assert.equal(overview.depthBins.bins.at(-1).count, 1);
    assert.equal(overview.location.total, 3);
    assert.equal(overviewData({ size: {} }, [{ path: "one", size: 1 }]).sizeBins, null);
});

test("timeline positions are relative to the first usable date, with incomplete rows marked", () => {
    const now = Date.UTC(2026, 0, 11);
    const timeline = timelineData({ introductions: [
        null, { type: "Bad", date: "invalid" },
        { type: "Context", date: "2026-01-01", complete: false },
        { type: "Skill", date: "2026-01-06" },
    ] }, now);
    assert.deepEqual(timeline.rows.map((row) => row.position), [0, 50]);
    assert.deepEqual(timeline.rows.map((row) => row.incomplete), [true, false]);
    assert.equal(timeline.incomplete, true);
    assert.deepEqual(timelineData({}, now).rows, []);
    assert.equal(timelineData({ introductions: [{ type: "Skill", date: now }] }, now).rows[0].position, 0);
});

test("topic groups count each file once and rank topics without reordering the study labels", () => {
    const report = topicData({
        files: [{ path: "z", read: true, topics: ["testing", "build_and_run"] },
                { path: "a", read: true, topics: ["testing"],
                  headings: [{ text: "Unit", topics: ["testing"], inherited: true }] }],
        counts: { testing: 2, build_and_run: 1 },
    });
    const build = report.groups.find((group) => group.label === "Build");
    assert.equal(report.read, 2);
    assert.equal(build.count, 2);
    assert.equal(build.labels[0], "Build and run");
    assert.equal(build.topics[0].label, "Testing");
    assert.equal(report.files[0].headings[0].found, "Testing (from its section)");
});
