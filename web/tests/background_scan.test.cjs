// Run with node --test web/tests/background_scan.test.cjs
const assert = require("node:assert/strict");
const { readFileSync } = require("node:fs");
const { join } = require("node:path");
const { test } = require("node:test");
const vm = require("node:vm");

const script = readFileSync(join(__dirname, "../js/scripts.js"), "utf8");
const preview = { repository: "owner/repo", branch: "main", sha: "a".repeat(40), complete: false };

function scanner(replies) {
    const requests = [];
    const page = {
        document: { getElementById: () => ({ addEventListener() {} }) },
        async fetch(url, { signal }) {
            requests.push({ url, signal });
            const data = replies.shift();
            return { ok: !data.error, text: async () => JSON.stringify(data) };
        },
    };
    vm.runInNewContext(script, page);
    return { requests, finish: page.finishScan };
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
        const { requests, finish } = scanner([{ ...preview, directories: 4 }, reply]);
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
