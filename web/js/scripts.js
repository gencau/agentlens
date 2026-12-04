const form = document.getElementById("analyze-form");
const input = document.getElementById("repo");
const button = document.getElementById("analyze-button");
const results = document.getElementById("results");
const suggestions = document.getElementById("repo-suggestions");
const hint = document.getElementById("repo-hint");

// ---- Repo suggestions -------------------------------------------------------
// Once the text contains "owner/", fetch that owner's repos once and put them in
// the <datalist>; the browser then filters them as the user keeps typing.

const SUGGEST_DELAY_MS = 300;   // wait for typing to pause before calling the server
const OWNER_PATTERN = /^[A-Za-z0-9-]{1,39}$/;

let suggestedOwner = "";        // owner whose repos are currently in the datalist
let suggestTimer = null;
let suggestRequest = null;      // AbortController of the request in flight

input.addEventListener("input", () => {
    const text = input.value.trim();
    const slash = text.indexOf("/");
    const owner = slash > 0 ? text.slice(0, slash) : "";

    // Same owner as the list we already have: nothing to fetch.
    if (owner && owner.toLowerCase() === suggestedOwner.toLowerCase()) return;

    clearTimeout(suggestTimer);
    if (suggestRequest) suggestRequest.abort();
    clearSuggestions();

    if (!owner) return;
    if (!OWNER_PATTERN.test(owner)) {
        showHint("“" + owner + "” is not a valid GitHub owner name.", true);
        return;
    }

    suggestTimer = setTimeout(() => loadSuggestions(owner), SUGGEST_DELAY_MS);
});

// Picking a suggestion starts the analysis right away.
// There is no dedicated "option selected" event for <datalist>, so we look at how
// the text changed: picking an option replaces the whole value in one go (inputType
// "insertReplacementText", or a plain Event without inputType in some browsers),
// while typing gives "insertText". Checking both the input type and an exact match
// avoids starting an analysis when someone types "owner/repo" on their way to
// "owner/repo-longer".
input.addEventListener("input", (event) => {
    const replacedWhole = !event.inputType || event.inputType === "insertReplacementText";
    if (!replacedWhole) return;

    const value = input.value.trim();
    const isSuggestion = [...suggestions.options].some((option) => option.value === value);
    if (isSuggestion && input.checkValidity()) {
        form.requestSubmit();
    }
});

async function loadSuggestions(owner) {
    const request = new AbortController();
    suggestRequest = request;
    showHint("Loading repositories for " + owner + "…");

    try {
        const response = await fetch("/api/repos?owner=" + encodeURIComponent(owner),
                                     { signal: request.signal });
        let data = null;
        try { data = await response.json(); } catch { /* not JSON */ }

        if (!response.ok) {
            const message = response.status === 404
                ? "No GitHub user or organization named “" + owner + "”."
                : (data && data.error) || ("Could not load repositories (HTTP " + response.status + ").");
            showHint(message, true);
            return;
        }

        const repos = (data && data.repos) || [];
        suggestions.replaceChildren(...repos.map((name) => {
            const option = document.createElement("option");
            option.value = owner + "/" + name;
            return option;
        }));
        suggestedOwner = owner;

        if (repos.length === 0) {
            showHint(owner + " has no public repositories.");
        } else if (data.complete === false) {
            showHint("Suggesting " + owner + "’s " + repos.length +
                     " most recently active repositories. Others can still be typed in full.");
        } else {
            showHint("");
        }
    } catch (err) {
        if (err.name !== "AbortError") {
            showHint("Could not load repositories (" + err.message + ").", true);
        }
    } finally {
        if (suggestRequest === request) suggestRequest = null;
    }
}

function clearSuggestions() {
    suggestedOwner = "";
    suggestions.replaceChildren();
    showHint("");
}

function showHint(message, isError = false) {
    hint.textContent = message;
    hint.className = isError ? "hint error" : "hint";
}

// ---- Analysis ---------------------------------------------------------------

form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (button.disabled) return;  // an analysis is already running
    const repo = input.value.trim();

    button.disabled = true;
    showMessage("Analyzing " + repo + "…");

    try {
        const response = await fetch("/api/analyze?repo=" + encodeURIComponent(repo));
        const text = await response.text();

        // The API answers in JSON ({"error": ...} on failure); fall back to the raw
        // text in case something in between (a proxy, a crash) returns something else.
        let data = null;
        try { data = JSON.parse(text); } catch { /* not JSON */ }

        if (!response.ok) {
            showError((data && data.error) || text || ("HTTP " + response.status));
        } else if (!data) {
            showError("The server returned an unexpected response.");
        } else {
            showResults(data);
        }
    } catch (err) {
        showError("Could not reach the AgentLens server (" + err.message + ").");
    } finally {
        button.disabled = false;
    }
});

function showMessage(message) {
    results.replaceChildren(element("p", message, "message"));
}

function showError(message) {
    results.replaceChildren(element("p", message, "message error"));
}

// Tile order follows ConfigType in agentlens_core/agent_configs/config_types.h.
// Types not listed here still get a tile, after these.
const TYPE_ORDER = ["Context", "Command", "Subagent", "Skill", "Settings", "Hook", "Rule", "MCP"];

function showResults(data) {
    const files = data.files || [];
    const children = [buildSummary(data, files)];

    if (data.complete === false) {
        children.push(element("p",
            "GitHub truncated the file tree for this repository, so some files may be missing.",
            "notice"));
    }

    children.push(buildAnalytics(data, files));

    if (files.length === 0) {
        children.push(element("p", "No agent configuration files found.", "message"));
    } else {
        const tiles = document.createElement("div");
        tiles.className = "tiles";
        for (const [type, typeFiles] of groupByType(files)) {
            tiles.appendChild(buildTile(type, typeFiles));
        }
        children.push(tiles);
    }

    results.replaceChildren(...children);
}

function buildSummary(data, files) {
    const summary = document.createElement("div");
    summary.className = "summary";

    const title = document.createElement("h2");
    title.appendChild(safeLink("https://github.com/" + data.repository, data.repository));
    summary.appendChild(title);

    const typeCount = new Set(files.map((f) => f.type)).size;
    const chips = document.createElement("div");
    chips.className = "chips";
    chips.append(
        element("span", "branch: " + (data.branch || "?"), "chip"),
        element("span", plural(files.length, "file"), "chip accent"),
        element("span", plural(typeCount, "type"), "chip"));
    summary.appendChild(chips);

    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.id = "analytics-toggle";
    toggle.className = "link-button";
    toggle.setAttribute("aria-controls", "analytics-card");
    toggle.setAttribute("aria-expanded", String(analyticsOpen));
    toggle.append(icon("icon-analytics"), "Analytics");
    toggle.addEventListener("click", () => setAnalyticsOpen(!analyticsOpen));
    summary.appendChild(toggle);
    return summary;
}

// ---- Analytics card -----------------------------------------------------------
// Expects data.analytics.size = { total_size, min_size, max_size, mean_size, median_size }
// (bytes), as written by to_json(SizeStats) in agentlens_core/analytics/structure.cpp.

let analyticsOpen = false;   // once opened, stays open for the next analyses

function setAnalyticsOpen(open) {
    analyticsOpen = open;
    const card = document.getElementById("analytics-card");
    const toggle = document.getElementById("analytics-toggle");
    if (card) card.hidden = !open;
    if (toggle) toggle.setAttribute("aria-expanded", String(open));
}

function buildAnalytics(data, files) {
    const card = document.createElement("section");
    card.id = "analytics-card";
    card.className = "analytics";
    card.hidden = !analyticsOpen;
    card.setAttribute("aria-labelledby", "analytics-title");

    const header = document.createElement("header");
    header.className = "analytics-header";
    const title = document.createElement("h3");
    title.id = "analytics-title";
    title.append(icon("icon-analytics"), "Analytics");

    const close = document.createElement("button");
    close.type = "button";
    close.className = "icon-button";
    close.setAttribute("aria-label", "Close analytics");
    close.appendChild(icon("icon-close"));
    close.addEventListener("click", () => {
        setAnalyticsOpen(false);
        document.getElementById("analytics-toggle")?.focus();
    });
    header.append(title, close);

    const grid = document.createElement("div");
    grid.className = "analytics-grid";
    grid.append(
        buildSizeSection(data.analytics && data.analytics.size, files.length),
        buildPlaceholderSection("By type",
            "How the files split across config types, and which type is most common."),
        buildPlaceholderSection("By location",
            "How many files sit at the top level versus in folders, and how deep they go."));

    card.append(header, grid);
    return card;
}

const SIZE_ROWS = [
    ["Smallest", "min_size"],
    ["Median", "median_size"],
    ["Mean", "mean_size"],
    ["Largest", "max_size"],
];

function buildSizeSection(size, fileCount) {
    const section = analyticsSection("Size");

    if (!size) {
        section.appendChild(element("p", "The server did not send size analytics.", "analytics-note"));
        return section;
    }
    if (fileCount === 0) {
        section.appendChild(element("p", "No agent configuration files to measure.", "analytics-note"));
        return section;
    }

    const table = document.createElement("table");
    table.className = "stats-table";
    table.appendChild(element("caption", "Across " + plural(fileCount, "file")));

    const head = table.createTHead().insertRow();
    for (const [text, className] of [["Metric", ""], ["Size", "num"]]) {
        const th = element("th", text, className);
        th.scope = "col";
        head.appendChild(th);
    }

    const body = table.createTBody();
    for (const [label, key] of SIZE_ROWS) {
        body.appendChild(sizeRow(label, size[key]));
    }
    table.createTFoot().appendChild(sizeRow("Total", size.total_size));

    section.appendChild(table);
    return section;
}

function sizeRow(label, bytes) {
    const row = document.createElement("tr");
    const th = element("th", label);
    th.scope = "row";
    const valid = Number.isFinite(bytes) && bytes >= 0;
    const value = element("td", valid ? formatBytes(bytes) : "—", "num");
    if (valid) value.title = BYTE_COUNT.format(bytes) + (bytes === 1 ? " byte" : " bytes");
    row.append(th, value);
    return row;
}

function buildPlaceholderSection(title, description) {
    const section = analyticsSection(title, "placeholder");
    section.querySelector("h4").appendChild(element("span", "Coming soon", "soon"));
    section.appendChild(element("p", description, "analytics-note"));
    return section;
}

function analyticsSection(title, extraClass) {
    const section = document.createElement("section");
    section.className = "analytics-section" + (extraClass ? " " + extraClass : "");
    section.appendChild(element("h4", title));
    return section;
}

const BYTE_COUNT = new Intl.NumberFormat();

// Steps of 1024: under 1024 bytes in whole bytes, then KB, MB, ... with one decimal.
function formatBytes(bytes) {
    if (bytes < 1024) return bytes + " B";
    const units = ["KB", "MB", "GB", "TB"];
    let value = bytes / 1024;
    let unit = 0;
    // Check the value as it will be displayed, so e.g. 1,048,575 bytes is "1.0 MB", not "1024.0 KB".
    while (Number(value.toFixed(1)) >= 1024 && unit < units.length - 1) {
        value /= 1024;
        unit++;
    }
    return value.toFixed(1) + " " + units[unit];
}

// An icon from the sprite at the top of index.html. Decorative: the text next to it says what it is.
function icon(id) {
    const SVG_NS = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("class", "icon");
    svg.setAttribute("aria-hidden", "true");
    const use = document.createElementNS(SVG_NS, "use");
    use.setAttribute("href", "#" + id);
    svg.appendChild(use);
    return svg;
}

function buildTile(type, typeFiles) {
    const tile = document.createElement("article");
    tile.className = "tile";

    const header = document.createElement("header");
    header.className = "tile-header";
    header.append(element("h3", type), element("span", String(typeFiles.length), "count"));
    tile.appendChild(header);

    const list = document.createElement("ul");
    for (const file of typeFiles) {
        const item = document.createElement("li");
        item.appendChild(pathLink(file));
        list.appendChild(item);
    }
    tile.appendChild(list);

    // Scroll cues: a line under the header once scrolled, a fade while more is below.
    const updateScrollCues = () => {
        tile.classList.toggle("scrolled", list.scrollTop > 0);
        tile.classList.toggle("has-more", list.scrollTop + list.clientHeight < list.scrollHeight - 1);
    };
    list.addEventListener("scroll", updateScrollCues, { passive: true });
    requestAnimationFrame(updateScrollCues);   // after layout, once sizes are known
    return tile;
}

// Groups files by type in TYPE_ORDER, with paths sorted alphabetically in each group.
function groupByType(files) {
    const groups = new Map();
    for (const file of files) {
        const type = file.type || "Other";
        if (!groups.has(type)) groups.set(type, []);
        groups.get(type).push(file);
    }
    const rank = (type) => {
        const i = TYPE_ORDER.indexOf(type);
        return i === -1 ? TYPE_ORDER.length : i;
    };
    return [...groups.entries()]
        .sort(([a], [b]) => rank(a) - rank(b) || a.localeCompare(b))
        .map(([type, list]) => [type, list.sort((x, y) => x.path.localeCompare(y.path))]);
}

// Segments longer than this may break inside, so they can never overflow the tile.
const LONG_SEGMENT = 32;

// Shows the folders muted and the file name bold, linked to the file on GitHub.
// Each segment ("dir/", "file.md") is kept on one line and a <wbr> after every "/"
// lets long paths wrap only between segments.
function pathLink(file) {
    const path = file.path || "";
    const parts = path.split("/");
    const link = safeLink(file.link, null, "path");
    link.title = path;

    parts.forEach((part, i) => {
        const isFile = i === parts.length - 1;
        const text = isFile ? part : part + "/";
        const classes = (isFile ? "file" : "dir") + (text.length > LONG_SEGMENT ? " seg long" : " seg");
        link.appendChild(element("span", text, classes));
        if (!isFile) link.appendChild(document.createElement("wbr"));
    });
    return link;
}

// Only GitHub URLs become links; anything else is shown as plain text.
function safeLink(url, text, className) {
    const isGitHub = typeof url === "string" && url.startsWith("https://github.com/");
    const el = document.createElement(isGitHub ? "a" : "span");
    if (isGitHub) {
        el.href = url;
        el.target = "_blank";
        el.rel = "noopener noreferrer";
    }
    if (text) el.textContent = text;
    if (className) el.className = className;
    return el;
}

function plural(n, word) {
    return n + " " + word + (n === 1 ? "" : "s");
}

// textContent (not innerHTML) so repo and file names are never interpreted as HTML.
function element(tag, text, className) {
    const el = document.createElement(tag);
    el.textContent = text;
    if (className) el.className = className;
    return el;
}
