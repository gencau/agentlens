// Run with node --test web/tests/panels.test.cjs
const assert = require("node:assert/strict");
const { after, test } = require("node:test");
const { readCommits } = require("../js/maintenance/commit-data.js");
const { jointEditsPanel } = require("../js/maintenance/joint-edits.js");
const { buildMaintenance } = require("../js/maintenance/maintenance.js");
const { referencesPanel } = require("../js/maintenance/references.js");
const { lazyPanel } = require("../js/shared/panels.js");
const { createCard, tabs } = require("../js/shared/tabs.js");

// Only the DOM operations used by the panels and card controls.
class TestElement extends EventTarget {
    children = [];
    attributes = {};
    style = {};
    isConnected = true;

    get childElementCount() { return this.children.length; }
    append(...children) { this.children.push(...children); }
    appendChild(child) { this.append(child); }
    replaceChildren(...children) { this.children = children; }
    setAttribute(name, value) { this.attributes[name] = value; }
    click() { this.dispatchEvent(new Event("click")); }
    focus() { document.activeElement = this; }
    remove() {}
}

globalThis.document = {
    createElement: () => new TestElement(),
    createElementNS: () => new TestElement(),
};
after(() => { delete globalThis.document; });

function deferred() {
    let resolve;
    let reject;
    const promise = new Promise((done, fail) => {
        resolve = done;
        reject = fail;
    });
    return { promise, resolve, reject };
}

test("a panel shares a pending load, retries a failure and keeps a successful result", async () => {
    const first = deferred();
    let calls = 0;
    const tab = lazyPanel("topics", "Loading", () => ++calls === 1 ? first.promise : "ready", (value) => [value]);
    const pending = tab.load();
    await tab.load();
    assert.equal(calls, 1);
    first.reject(new Error("Unavailable"));
    await pending;
    assert.equal(tab.panel.children[0].textContent, "Unavailable");
    await tab.load();
    await tab.load();
    assert.equal(calls, 2);
    assert.deepEqual(tab.panel.children, ["ready"]);
});

test("late replies cannot render or reset a replacement request", async () => {
    for (const failure of [false, true]) {
        const first = deferred();
        const signals = [];
        const rendered = [];
        const tab = lazyPanel("permissions", "Loading", (signal) => {
            signals.push(signal);
            return signals.length === 1 ? first.promise : "new";
        }, (value) => {
            rendered.push(value);
            return [value];
        });

        const pending = tab.load();
        tab.cancel();
        await tab.load();
        assert.equal(signals[0].aborted, true);
        if (failure) first.reject(new Error("Old failure"));
        else first.resolve("old");
        await pending;
        await tab.load();
        assert.equal(signals.length, 2);
        assert.deepEqual(rendered, ["new"]);
        assert.deepEqual(tab.panel.children, ["new"]);
    }
});

test("closing Maintenance while commits load prevents tab construction and follow-up scans", async () => {
    const pending = deferred();
    const api = { repo: "owner/repo", getCommits: () => pending.promise };
    const card = buildMaintenance(api, [], { open: true, tab: 4 });
    const loading = card.restore();
    card.toggle.click();
    assert.equal(card.element.hidden, true);
    let read = false;
    pending.resolve({ get files() { read = true; return {}; } });
    await loading;
    assert.equal(read, false);
    assert.equal(card.state.tab, 4);
    assert.equal(card.toggle.attributes["aria-expanded"], "false");
});

test("card controls, selected tabs and close focus belong to one card instance", () => {
    const first = createCard("test", "Test", { onOpen() {} });
    const second = createCard("test", "Test", { onOpen() {} });
    const loaded = [];
    const panels = tabs("test", ["A", "B"].map((label) => ({
        label, panel: new TestElement(), load: () => loaded.push(label),
    })), first.state);
    first.toggle.click();
    const buttons = panels.element.children[0].children;
    buttons[0].dispatchEvent(Object.assign(new Event("keydown"), { key: "ArrowLeft" }));
    assert.deepEqual(loaded, ["B"]);
    assert.equal(document.activeElement, buttons[1]);
    assert.deepEqual(first.state, { open: true, tab: 1 });
    assert.deepEqual(second.state, { open: false, tab: 0 });
    const close = first.element.children[0].children[1];
    close.click();
    assert.equal(document.activeElement, first.toggle);
    assert.deepEqual(first.state, { open: false, tab: 1 });
});

test("co-evolution pairs start unfiltered and keep cross-type partners when a file is picked", () => {
    const commits = [{ sha: "a", date: "2026-01-01" }, { sha: "b", date: "2026-01-02" }];
    const byPath = new Map([["AGENTS.md", { path: "AGENTS.md", type: "Context" }],
                            ["SKILL.md", { path: "SKILL.md", type: "Skill" }],
                            ["other/SKILL.md", { path: "other/SKILL.md", type: "Skill" }],
                            ["single.md", { path: "single.md", type: "Rule" }]]);
    const files = Object.fromEntries([...byPath.keys()].map((path) =>
        [path, { commits: path === "single.md" ? commits.slice(0, 1) : commits, complete: true }]));
    const panel = jointEditsPanel(readCommits({ files }, byPath), "owner/repo", byPath);
    const [count, type, file] = panel.children[1].children;
    assert.equal(count.textContent, "3 pairs");
    assert.deepEqual(type.children.map((option) => option.value), ["", "Context", "Skill"]);
    type.value = "Skill";
    type.dispatchEvent(new Event("change"));
    assert.deepEqual(file.children.map((option) => option.value).sort(), ["", "SKILL.md", "other/SKILL.md"]);
    file.value = "SKILL.md";
    file.dispatchEvent(new Event("change"));
    assert.equal(count.textContent, "2 pairs");
});

test("reference panels share a response and preserve file details across switches", async (t) => {
    const missing = { text: "old.js", status: "missing", line: 4,
                      broken: { path: "old.js", sha: "abc12345", date: "2026-01-01" } };
    const glob = { text: "gone/**", kind: "glob", status: "no_match", line: 8 };
    const files = [{ path: "AGENTS.md", references: [missing, glob] },
                   { path: "CLAUDE.md", references: [missing] }];
    const fetch = t.mock.method(globalThis, "fetch", async () => new Response(JSON.stringify({ files })));
    const panel = referencesPanel({ repo: "owner/repo", query: "repo=owner/repo" });
    await panel.load();
    const [switcher, commits, byFile] = panel.panel.children.at(-1).children;
    const [first, second] = switcher.children;
    assert.equal(first.textContent, "Broken references by commit");
    assert.equal(second.textContent, "Broken references by file");
    assert.equal(commits.hidden, false);
    assert.equal(byFile.hidden, true);
    assert.equal(byFile.childElementCount, 0);
    assert.match(commits.children[1].textContent, /1 broken reference appears only/);
    assert.match(commits.children[2].className, /reference-commit/);
    second.click();
    assert.equal(commits.hidden, true);
    assert.equal(byFile.hidden, false);
    assert.equal(byFile.childElementCount, 2);
    const block = byFile.children[0];
    first.click();
    second.click();
    assert.equal(byFile.children[0], block);
    assert.equal(byFile.childElementCount, 2);
    assert.equal(fetch.mock.callCount(), 1);
});

test("a single broken path stays visible by file when no commit has shared references", async (t) => {
    const files = [{ path: "AGENTS.md", references: [{ text: "gone.js", status: "missing", line: 2 }] }];
    t.mock.method(globalThis, "fetch", async () => new Response(JSON.stringify({ files, complete: false })));
    const state = { tab: 1 };
    const panel = referencesPanel({ repo: "owner/repo", query: "repo=owner/repo" }, state);
    await panel.load();
    const [switcher, commits, byFile] = panel.panel.children.at(-1).children;
    assert.equal(byFile.hidden, false);
    assert.equal(byFile.childElementCount, 1);
    switcher.children[0].click();
    assert.equal(state.tab, 0);
    assert.match(commits.children[0].textContent, /No single commit/);
    assert.match(commits.children[1].textContent, /1 broken reference/);
    assert.match(panel.panel.children.at(-2).textContent, /Not everything could be checked/);
});
