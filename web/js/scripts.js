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
        showResults(await getJson("/api/analyze?repo=" + encodeURIComponent(repo)));
    } catch (err) {
        showError(err.message);
    } finally {
        button.disabled = false;
    }
});

// GETs a JSON reply. Throws an Error with a message fit for display on failure.
async function getJson(url) {
    let response;
    try {
        response = await fetch(url);
    } catch (err) {
        throw new Error("Could not reach the AgentLens server (" + err.message + ").");
    }
    const text = await response.text();

    // The API answers in JSON ({"error": ...} on failure); fall back to the raw
    // text in case something in between (a proxy, a crash) returns something else.
    let data;
    let isJson = true;
    try { data = JSON.parse(text); } catch { isJson = false; }

    if (!response.ok) {
        throw new Error((isJson && data && data.error) || text || ("HTTP " + response.status));
    }
    if (!isJson) throw new Error("The server returned an unexpected response.");
    return data;
}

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
    const groups = groupByType(files);
    const analytics = isObject(data.analytics) ? data.analytics : {};
    const children = [buildSummary(data, files)];

    if (data.complete === false) {
        children.push(element("p",
            "GitHub truncated the file tree for this repository, so some files may be missing.",
            "notice"));
    }

    children.push(buildAnalytics(analytics, files, groups));
    maintenanceOpen = false;   // it fetches when opened, so each analysis starts closed
    children.push(buildMaintenance(data.repository));

    if (files.length === 0) {
        children.push(element("p", "No agent configuration files found.", "message"));
    } else {
        const tiles = document.createElement("div");
        tiles.className = "tiles";
        for (const [type, typeFiles] of groups) {
            tiles.appendChild(buildTile(type, typeFiles, typeAnalytics(analytics, type)));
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

    // Toggles for the cards below the summary, at the right end of the row.
    const actions = document.createElement("div");
    actions.className = "summary-actions";
    actions.append(
        cardToggle("analytics-toggle", "analytics-card", "icon-analytics", "Analytics",
                   analyticsOpen, () => setAnalyticsOpen(!analyticsOpen)),
        cardToggle("maintenance-toggle", "maintenance-card", "icon-maintenance", "Maintenance",
                   maintenanceOpen, () => setMaintenanceOpen(!maintenanceOpen, data.repository)));
    summary.appendChild(actions);
    return summary;
}

function cardToggle(id, cardId, iconId, label, open, onClick) {
    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.id = id;
    toggle.className = "link-button";
    toggle.setAttribute("aria-controls", cardId);
    toggle.setAttribute("aria-expanded", String(open));
    toggle.append(icon(iconId), label);
    toggle.addEventListener("click", onClick);
    return toggle;
}

// A card with an icon, a title and a close button that hands focus back to its toggle.
function cardShell(id, iconId, titleText, onClose) {
    const card = document.createElement("section");
    card.id = id;
    card.className = "analytics";
    card.setAttribute("aria-labelledby", id + "-title");

    const header = document.createElement("header");
    header.className = "analytics-header";
    const title = document.createElement("h3");
    title.id = id + "-title";
    title.append(icon(iconId), titleText);

    const close = document.createElement("button");
    close.type = "button";
    close.className = "icon-button";
    close.setAttribute("aria-label", "Close " + titleText.toLowerCase());
    close.appendChild(icon("icon-close"));
    close.addEventListener("click", onClose);
    header.append(title, close);

    card.appendChild(header);
    return card;
}

// ---- Maintenance patterns -------------------------------------------------------
// GET /api/getcommits?repo=owner/repo (handleGetCommits in agentlens_server/endpoints.cpp).
// The reply format isn't settled yet, so for now the card shows the raw JSON.
// The request is sent each time the card is opened.

let maintenanceOpen = false;
let maintenanceRequest = 0;   // id of the latest request; older replies are ignored

function buildMaintenance(repo) {
    const card = cardShell("maintenance-card", "icon-maintenance", "Maintenance patterns", () => {
        setMaintenanceOpen(false, repo);
        document.getElementById("maintenance-toggle")?.focus();
    });
    card.hidden = !maintenanceOpen;
    const body = document.createElement("div");
    body.id = "maintenance-body";
    card.appendChild(body);
    return card;
}

function setMaintenanceOpen(open, repo) {
    maintenanceOpen = open;
    const card = document.getElementById("maintenance-card");
    const toggle = document.getElementById("maintenance-toggle");
    if (card) card.hidden = !open;
    if (toggle) toggle.setAttribute("aria-expanded", String(open));
    if (open) loadMaintenance(repo);
}

async function loadMaintenance(repo) {
    const body = document.getElementById("maintenance-body");
    if (!body) return;
    const request = ++maintenanceRequest;
    body.replaceChildren(note("Loading commits for " + repo + "…"));

    let content;
    try {
        const data = await getJson("/api/getcommits?repo=" + encodeURIComponent(repo));
        content = [note("Raw server response from /api/getcommits."),
                   element("pre", JSON.stringify(data, null, 2), "raw-json")];
    } catch (err) {
        content = [element("p", err.message, "analytics-note error")];
    }
    // A newer request (card reopened) or a new analysis replaced this one.
    if (request === maintenanceRequest && body.isConnected) body.replaceChildren(...content);
}

// ---- Analytics -----------------------------------------------------------------
// Reads data.analytics, as written by handleAnalyze (agentlens_server/endpoints.cpp)
// with the to_json functions in agentlens_core/analytics/structure.cpp:
//   size              { total_size, min_size, max_size, mean_size, median_size }   (bytes)
//   location          { top_level, nested, max_depth }
//   size_by_type      { "<Type>": <size object>, ... }
//   location_by_type  { "<Type>": <location object>, ... }
// Only the keys above are read, so extra keys in these objects are ignored.
// The distribution charts are drawn from data.files (each file's size and path).

let analyticsOpen = false;   // once opened, stays open for the next analyses

function setAnalyticsOpen(open) {
    analyticsOpen = open;
    const card = document.getElementById("analytics-card");
    const toggle = document.getElementById("analytics-toggle");
    if (card) card.hidden = !open;
    if (toggle) toggle.setAttribute("aria-expanded", String(open));
}

function buildAnalytics(analytics, files, groups) {
    const fileCount = files.length;
    const card = cardShell("analytics-card", "icon-analytics", "Analytics", () => {
        setAnalyticsOpen(false);
        document.getElementById("analytics-toggle")?.focus();
    });
    card.hidden = !analyticsOpen;

    const grid = document.createElement("div");
    grid.className = "analytics-grid";
    const caption = "Across " + plural(fileCount, "file");
    grid.append(
        analyticsSection("Size", sizeContent(analytics.size, files, caption)),
        analyticsSection("By type", typeContent(analytics, fileCount, groups)),
        analyticsSection("Location", locationContent(analytics.location, files, caption)));

    card.appendChild(grid);
    return card;
}

// Per-type stats for one tile; undefined parts show a note instead of a table.
function typeAnalytics(analytics, type) {
    const pick = (byType) => (isObject(byType) && isObject(byType[type]) ? byType[type] : undefined);
    return { size: pick(analytics.size_by_type), location: pick(analytics.location_by_type) };
}

function analyticsSection(title, content) {
    const section = document.createElement("section");
    section.className = "analytics-section";
    section.append(element("h4", title), content);
    return section;
}

const SIZE_ROWS = [
    ["Smallest", "min_size"],
    ["Median", "median_size"],
    ["Mean", "mean_size"],
    ["Largest", "max_size"],
];

// Size and location sections: a distribution chart (from 2 files up) above the stats table.
function sizeContent(size, files, caption) {
    if (!isObject(size)) return note("The server did not send size analytics.");
    if (files.length === 0) return note("No agent configuration files to measure.");

    const table = statsTable(["Metric", "Size"], caption);
    for (const [label, key] of SIZE_ROWS) {
        table.tBodies[0].appendChild(statRow(label, sizeCell(size[key])));
    }
    table.createTFoot().appendChild(statRow("Total", sizeCell(size.total_size)));
    return withChart(sizeChart(files), table);
}

function locationContent(location, files, caption) {
    if (!isObject(location)) return note("The server did not send location analytics.");
    const fileCount = files.length;
    if (fileCount === 0) return note("No agent configuration files to locate.");

    const { top_level: top, nested, max_depth: depth } = location;
    const total = isCount(top) && isCount(nested) ? top + nested : fileCount;

    const table = statsTable(["Where", "Files"], caption);
    table.tBodies[0].append(
        statRow("Top level", countCell(top, total)),
        statRow("In folders", countCell(nested, total)));
    table.createTFoot().appendChild(statRow("Deepest folder level",
        cell(isCount(depth) ? NUMBER.format(depth) : "—",
             "Folders between the repository root and the most deeply nested file")));
    return withChart(depthChart(files), table);
}

function withChart(chart, table) {
    const content = document.createDocumentFragment();
    if (chart) content.appendChild(chart);
    content.appendChild(table);
    return content;
}

// One row per type, most common first, with its share of the files and total size.
function typeContent(analytics, fileCount, groups) {
    if (fileCount === 0) return note("No agent configuration files to compare.");

    const byCount = [...groups].sort(([, a], [, b]) => b.length - a.length);  // stable: ties keep tile order
    const table = statsTable(["Type", "Files", "Size"], "Across " + plural(groups.length, "type"));
    for (const [type, typeFiles] of byCount) {
        const size = typeAnalytics(analytics, type).size;
        const name = document.createDocumentFragment();
        name.append(type, meter(typeFiles.length / fileCount));
        table.tBodies[0].appendChild(statRow(name,
            countCell(typeFiles.length, fileCount),
            sizeCell(size && size.total_size)));
    }
    const overall = isObject(analytics.size) ? analytics.size.total_size : undefined;
    table.createTFoot().appendChild(statRow("Total", countCell(fileCount), sizeCell(overall)));
    return table;
}

// A table with column headers (all but the first right-aligned) and an empty body.
function statsTable(headers, caption) {
    const table = document.createElement("table");
    table.className = "stats-table";
    if (caption) table.appendChild(element("caption", caption));
    const head = table.createTHead().insertRow();
    headers.forEach((text, i) => {
        const th = element("th", text, i > 0 ? "num" : "");
        th.scope = "col";
        head.appendChild(th);
    });
    table.createTBody();
    return table;
}

// label: text, or nodes built with textContent.
function statRow(label, ...cells) {
    const row = document.createElement("tr");
    const th = document.createElement("th");
    th.append(label);
    th.scope = "row";
    row.append(th, ...cells);
    return row;
}

function cell(content, title) {
    const td = document.createElement("td");
    td.className = "num";
    td.append(content);
    if (title) td.title = title;
    return td;
}

// "3.0 KB", with the exact byte count as a tooltip.
function sizeCell(bytes) {
    if (!isCount(bytes)) return cell("—");
    return cell(formatBytes(bytes), NUMBER.format(bytes) + (bytes === 1 ? " byte" : " bytes"));
}

// "28" followed by a muted "97%" when a total is given.
function countCell(count, total) {
    if (!isCount(count)) return cell("—");
    const content = document.createDocumentFragment();
    content.append(NUMBER.format(count));
    if (total > 0) content.append(element("span", Math.round((100 * count) / total) + "%", "share"));
    return cell(content);
}

function note(text) {
    return element("p", text, "analytics-note");
}

// ---- Distribution charts ---------------------------------------------------------

const MAX_BINS = 8;

// Files per size range. Each range is twice as wide as the one before (1–2 KB,
// 2–4 KB, ...) because config files span orders of magnitude: with equal widths
// nearly every file would land in the first range.
function sizeChart(files) {
    const sizes = files.map((f) => f.size).filter(isCount);
    if (sizes.length < 2) return null;

    const exponents = sizes.map(log2Floor);           // file in [2^e, 2^(e+1)) bytes
    let lo = exponents.reduce((a, b) => Math.min(a, b));
    let hi = exponents.reduce((a, b) => Math.max(a, b));
    if (hi - lo < 2) {                                // at least 3 ranges, data in the middle
        lo = Math.max(0, lo - 1);
        hi = Math.max(hi, lo + 2);
    }
    // Ranges of x4, x8, ... when doubling would need more than MAX_BINS columns.
    const step = Math.ceil((hi - lo + 1) / MAX_BINS);

    const bins = [];
    const edges = [];
    for (let e = lo; e <= hi; e += step) {
        const from = e === lo && sizes.includes(0) ? 0 : 2 ** e;
        const to = 2 ** (e + step);
        const count = exponents.filter((x) => x >= e && x < e + step).length;
        edges.push(edgeLabel(from));
        bins.push({ count, title: edgeLabel(from) + " – " + edgeLabel(to) + ": " + share(count, sizes.length) });
    }
    edges.push(edgeLabel(2 ** (lo + bins.length * step)));
    return columnChart(bins, { name: "Files by size", caption: "File size", edges });
}

// Files per number of folders between the repository root and the file.
function depthChart(files) {
    if (files.length < 2) return null;
    const depths = files.map((f) => (String(f.path || "").match(/\//g) || []).length);
    const deepest = depths.reduce((a, b) => Math.max(a, b), 2);   // at least 0, 1, 2
    const last = Math.min(deepest, MAX_BINS - 1);                // deeper files share the last column

    const bins = [];
    for (let d = 0; d <= last; d++) {
        const folded = d === last && deepest > last;
        const count = depths.filter((x) => (folded ? x >= d : x === d)).length;
        const where = d === 0 ? "Top level"
            : folded ? d + " or more folders deep"
            : plural(d, "folder") + " deep";
        bins.push({ count, tick: folded ? d + "+" : String(d), title: where + ": " + share(count, files.length) });
    }
    return columnChart(bins, { name: "Files by folder depth", caption: "Folder depth (0 = top level)" });
}

// A small column chart: one column per bin with its count on top and the details
// as a tooltip. With edges (n + 1 labels) the ticks mark the boundaries between
// columns, as in a histogram of ranges; otherwise each column is labeled under it.
function columnChart(bins, { name, caption, edges }) {
    const figure = document.createElement("figure");
    figure.className = "chart";
    figure.setAttribute("role", "img");
    figure.setAttribute("aria-label", name + ". " + bins.map((b) => b.title).join("; "));
    figure.style.setProperty("--bins", bins.length);

    const plot = document.createElement("div");
    plot.className = "chart-plot";
    const axis = document.createElement("div");
    axis.className = "chart-axis";

    const max = bins.reduce((m, b) => Math.max(m, b.count), 1);
    const every = bins.length > 5 ? 2 : 1;   // narrow columns: label every other edge
    bins.forEach((bin, i) => {
        const column = document.createElement("div");
        column.className = "chart-col";
        column.title = bin.title;
        if (bin.count > 0) {
            const bar = element("span", "", "chart-bar");
            bar.style.height = (100 * bin.count) / max + "%";
            column.append(element("span", NUMBER.format(bin.count), "chart-value"), bar);
        }
        plot.appendChild(column);

        const slot = document.createElement("div");
        if (!edges) {
            slot.appendChild(element("span", bin.tick, "chart-tick"));
        } else {
            if (i % every === 0) slot.appendChild(element("span", edges[i], "chart-tick start"));
            if (i === bins.length - 1 && bins.length % every === 0) {
                slot.appendChild(element("span", edges[i + 1], "chart-tick end"));
            }
        }
        axis.appendChild(slot);
    });

    figure.append(plot, axis, element("figcaption", caption, "chart-caption"));
    return figure;
}

// A thin bar showing a fraction (0–1). Decorative: the row prints the number.
function meter(fraction) {
    const track = element("span", "", "meter");
    track.setAttribute("aria-hidden", "true");
    const fill = element("span", "", "meter-fill");
    fill.style.width = Math.min(100, Math.max(0, 100 * fraction)) + "%";
    track.appendChild(fill);
    return track;
}

// "5 files (24%)"
function share(count, total) {
    return plural(count, "file") + " (" + Math.round((100 * count) / total) + "%)";
}

// Largest e with 2^e <= bytes (0 for 0 and 1). Exact, unlike Math.log2 near powers of two.
function log2Floor(bytes) {
    let e = 0;
    while (2 ** (e + 1) <= bytes) e++;
    return e;
}

// Range edges are powers of two, so they print as whole numbers: "512 B", "4 KB", "1 MB".
function edgeLabel(bytes) {
    const units = ["B", "KB", "MB", "GB", "TB"];
    let unit = 0;
    while (bytes >= 1024 && unit < units.length - 1) {
        bytes /= 1024;
        unit++;
    }
    return bytes + " " + units[unit];
}

function isObject(value) {
    return value !== null && typeof value === "object" && !Array.isArray(value);
}

function isCount(value) {
    return Number.isFinite(value) && value >= 0;
}

const NUMBER = new Intl.NumberFormat();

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

// A tile shows either its file list or, after clicking the analytics button in its
// header, the size and location stats for its type. Both scroll inside the tile.
function buildTile(type, typeFiles, stats) {
    const tile = document.createElement("article");
    tile.className = "tile";

    const list = document.createElement("ul");
    list.className = "tile-body";
    for (const file of typeFiles) {
        const item = document.createElement("li");
        item.appendChild(pathLink(file));
        list.appendChild(item);
    }

    // Size and Location side by side when the tile is wide enough, stacked otherwise.
    const statsGrid = document.createElement("div");
    statsGrid.className = "tile-stats-grid";
    for (const [title, content] of [["Size", sizeContent(stats.size, typeFiles)],
                                    ["Location", locationContent(stats.location, typeFiles)]]) {
        const group = document.createElement("section");
        group.append(element("h4", title), content);
        statsGrid.appendChild(group);
    }
    const panel = document.createElement("div");
    panel.className = "tile-body tile-stats";
    panel.hidden = true;
    panel.appendChild(statsGrid);

    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.className = "icon-button";
    toggle.setAttribute("aria-label", type + " analytics");
    toggle.setAttribute("aria-pressed", "false");
    toggle.title = "Show analytics";
    toggle.appendChild(icon("icon-analytics"));

    const actions = document.createElement("div");
    actions.className = "tile-actions";
    actions.append(element("span", String(typeFiles.length), "count"), toggle);

    const header = document.createElement("header");
    header.className = "tile-header";
    header.append(element("h3", type), actions);
    tile.append(header, list, panel);

    // Scroll cues: a line under the header once scrolled, a fade while more is below.
    const visibleBody = () => (panel.hidden ? list : panel);
    const updateScrollCues = () => {
        const body = visibleBody();
        tile.classList.toggle("scrolled", body.scrollTop > 0);
        tile.classList.toggle("has-more", body.scrollTop + body.clientHeight < body.scrollHeight - 1);
    };
    for (const body of [list, panel]) {
        body.addEventListener("scroll", updateScrollCues, { passive: true });
    }

    toggle.addEventListener("click", () => {
        const showStats = panel.hidden;
        panel.hidden = !showStats;
        list.hidden = showStats;
        toggle.setAttribute("aria-pressed", String(showStats));
        toggle.title = showStats ? "Show files" : "Show analytics";
        updateScrollCues();
    });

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
