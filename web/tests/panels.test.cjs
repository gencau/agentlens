// Run with node --test web/tests/panels.test.cjs
const assert = require("node:assert/strict");
const { after, test } = require("node:test");
const { buildMaintenance } = require("../js/maintenance/maintenance.js");
const { lazyPanel } = require("../js/shared/panels.js");
const { createCard, tabs } = require("../js/shared/tabs.js");

// Only the DOM operations used by the panel loaders and card controls.
class TestElement extends EventTarget {
    children = [];
    attributes = {};
    isConnected = true;

    append(...children) { this.children.push(...children); }
    appendChild(child) { this.append(child); }
    replaceChildren(...children) { this.children = children; }
    setAttribute(name, value) { this.attributes[name] = value; }
    click() { this.dispatchEvent(new Event("click")); }
    focus() { document.activeElement = this; }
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
