// Run with node --test web/tests/background_scan.test.cjs
const assert = require("node:assert/strict");
const { afterEach, test } = require("node:test");
const { finishScan } = require("../js/analysis.js");
const { fetchHistory } = require("../js/maintenance/permission-history.js");
const { fetchCodeEvolution } = require("../js/maintenance/code-evolution.js");
const { analysisApi } = require("../js/shared/api.js");

const originalFetch = globalThis.fetch;
afterEach(() => {
    globalThis.fetch = originalFetch;
});

const preview = { repository: "owner/repo", branch: "main", sha: "a".repeat(40), complete: false };

function scanner(replies, httpError = false) {
    const requests = [];
    globalThis.fetch = async (url, { signal }) => {
        requests.push({ url, signal });
        const data = replies.shift();
        return { ok: !(httpError && data.error), text: async () => JSON.stringify(data) };
    };
    return { requests, finish: finishScan, history: fetchHistory, evolution: fetchCodeEvolution };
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

test("Timeline and Maintenance share pending commits until the file list refreshes", async () => {
    const { requests } = scanner([{ complete: false }, { complete: true }]);
    const partial = analysisApi(preview);
    assert.equal(analysisApi({ repository: "other/repo" }).query, "repo=other%2Frepo");
    const pending = partial.getCommits();
    assert.equal(partial.getCommits(), pending);

    const full = analysisApi({ ...preview, complete: true });
    const refreshed = full.getCommits();
    assert.notEqual(refreshed, pending);
    assert.equal((await pending).complete, false);
    assert.equal((await refreshed).complete, true);
    const url = "/api/getcommits?" + historyQuery;
    assert.deepEqual(requests.map((request) => request.url), [url, url]);
});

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

function pending(remaining, extra = {}) {
    return { complete: false, progress: { sha: preview.sha, more: true, remaining, ...extra } };
}

test("code evolution continues one snapshot until only final cutoffs remain", async () => {
    const { evolution, requests } = scanner([pending(212), pending(12), { complete: false, files: [] }]);
    const counts = [];
    const { signal } = new AbortController();
    const result = await evolution(historyQuery, preview.sha, signal, (data) => counts.push(data.progress.remaining));
    assert.deepEqual(counts, [212, 12]);
    assert.equal(result.complete, false);
    assert.equal(requests.length, 3);
    for (const request of requests) {
        assert.equal(request.url, "/api/codeevolution?" + historyQuery);
        assert.equal(request.signal, signal);
    }
});

test("code evolution keeps paging when new pages add work or need no file lists", async () => {
    const { evolution, requests } = scanner([
        pending(0, { history_pages: 5, more_history: true }),
        pending(240, { history_pages: 10, more_history: true }),
        pending(300, { history_pages: 14, more_history: false }),
        pending(100, { history_pages: 14, more_history: false }),
        { complete: true },
    ]);
    const counts = [];
    const result = await evolution(historyQuery, preview.sha, new AbortController().signal,
                                   (data) => counts.push(data.progress.remaining));
    assert.deepEqual(counts, [0, 240, 300, 100]);
    assert.equal(result.complete, true);
    assert.equal(requests.length, 5);
});

test("code evolution stops on repeated or regressing history pages", async () => {
    for (const pages of [5, 4, -1, 5.5]) {
        const { evolution } = scanner([pending(0, { history_pages: 5, more_history: true }),
                                       pending(0, { history_pages: pages, more_history: true })]);
        await assert.rejects(evolution(historyQuery, preview.sha, new AbortController().signal, () => {}), /progress/);
    }
});

test("code evolution stops for quota, cooldown, failure or unchanged work", async () => {
    for (const progress of [
        { more: false, rest_remaining: 500, message: "Reserve reached" },
        { retry_at: 5000 },
        { message: "Cache write failed" },
    ]) {
        const { evolution, requests } = scanner([pending(14, progress)]);
        const result = await evolution(historyQuery, preview.sha, new AbortController().signal, () => assert.fail());
        assert.equal(result.progress.remaining, 14);
        assert.equal(requests.length, 1);
    }
    for (const [reply, error] of [
        [pending(200), /progress/],
        [pending(201), /progress/],
        [pending(0), /progress/],
        [pending(1, { sha: base.sha }), /different/],
        [{ error: "GitHub rate limit reached" }, /rate limit/],
    ]) {
        const { evolution, requests } = scanner([pending(200), reply], true);
        await assert.rejects(evolution(historyQuery, preview.sha, new AbortController().signal, () => {}), error);
        assert.equal(requests.length, 2);
    }
});

test("stopping code evolution discards late batches and prevents the next request", async () => {
    const scan = new AbortController();
    const { evolution, requests } = scanner([pending(201)]);
    const task = evolution(historyQuery, preview.sha, scan.signal, () => assert.fail());
    scan.abort();
    assert.equal(await task, undefined);
    assert.equal(requests.length, 1);

    const second = new AbortController();
    const resumed = scanner([pending(201)]);
    await resumed.evolution(historyQuery, preview.sha, second.signal, () => second.abort());
    assert.equal(resumed.requests.length, 1);
});
