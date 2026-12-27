// Run with node --test web/tests/background_scan.test.cjs
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const { join } = require("node:path");
const { test } = require("node:test");
const vm = require("node:vm");

const script = readFileSync(join(__dirname, "../js/scripts.js"), "utf8");
const preview = { repository: "owner/repo", branch: "main", sha: "a".repeat(40), complete: false };

function scanner(replies, httpError = false) {
    const requests = [];
    const page = {
        document: { getElementById: () => ({ addEventListener() {} }) },
        async fetch(url, { signal }) {
            requests.push({ url, signal });
            const data = replies.shift();
            return { ok: !(httpError && data.error), text: async () => JSON.stringify(data) };
        },
    };
    vm.runInNewContext(script, page);
    return { requests, finish: page.finishScan, history: page.fetchHistory };
}

test("continues the preview commit and keeps the original branch", async () => {
    const { requests, finish } = scanner([
        { ...preview, directories: 92 },
        { ...preview, directories: 180 },
        { ...preview, branch: "", complete: true, files: ["AGENTS.md"] },
    ]);
    const counts = [];
    const { signal } = new AbortController();
    const result = await finish(preview, signal, (n) => counts.push(n));
    assert.equal(result.branch, preview.branch);
    assert.equal(result.complete, true);
    assert.deepEqual(counts, [92, 180]);
    assert.equal(requests.length, 3);
    for (const request of requests) {
        assert.equal(request.url, "/api/analyze?repo=owner%2Frepo&sha=" + preview.sha);
        assert.equal(request.signal, signal);
    }
});

test("stops if a batch gives no progress, changes commit or fails", async () => {
    for (const [reply, error] of [
        [{ ...preview, directories: 4 }, /progress/],
        [{ ...preview, sha: "b".repeat(40), complete: true }, /different/],
        [{ error: "GitHub rate limit reached" }, /rate limit/],
    ]) {
        const { requests, finish } = scanner([{ ...preview, directories: 4 }, reply], true);
        await assert.rejects(finish(preview, new AbortController().signal, () => {}), error);
        assert.equal(requests.length, 2);
    }
});

test("aborting a scan discards even a late completion", async () => {
    const { requests, finish } = scanner([{ ...preview, complete: true }]);
    const scan = new AbortController();
    const result = finish(preview, scan.signal, () => {});
    scan.abort();
    assert.equal(await result, undefined);
    assert.equal(requests.length, 1);
});

const historyQuery = "repo=owner%2Frepo&sha=" + preview.sha;
const base = { sha: "b".repeat(40) };

test("permission history resumes the selected earlier tree until the comparison is ready", async () => {
    const { requests, history } = scanner([
        { base, directories: 0 },
        { base, directories: 99 },
        { base, changes: [] },
    ]);
    const progress = [];
    const result = await history(historyQuery, "", new AbortController().signal, (batch) => progress.push(batch.directories));
    assert.deepEqual(progress, [0, 99]);
    assert.equal(result.changes.length, 0);
    const url = "/api/permission-history?" + historyQuery;
    assert.deepEqual(requests.map((r) => r.url), [url, url + "&base=" + base.sha, url + "&base=" + base.sha]);
});

test("permission history waits for the head and stops on errors or stalled progress", async () => {
    for (const reply of [{ waiting_for_head: true }, { base, error: "GitHub rate limit reached" }]) {
        const { requests, history } = scanner([reply]);
        const result = await history(historyQuery, "", new AbortController().signal, () => assert.fail());
        assert.equal(result.error, reply.error);
        assert.equal(result.waiting_for_head, reply.waiting_for_head);
        assert.equal(requests.length, 1);
    }
    const { history } = scanner([{ base, directories: 99 }, { base, directories: 99 }]);
    await assert.rejects(history(historyQuery, base.sha, new AbortController().signal, () => {}), /progress/);
});
