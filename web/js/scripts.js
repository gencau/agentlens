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

// Each type keeps one color everywhere (tiles, analytics, the maintenance filters and
// chart), chosen by its place in TYPE_ORDER rather than by how many files it has, so
// filtering never repaints a type. The colors are --type-1 ... --type-8 in style.css;
// unlisted types and "Other" share a gray. A type's color always sits next to its name.
function typeColor(type) {
    const i = TYPE_ORDER.indexOf(type);
    return i === -1 ? "var(--type-other)" : "var(--type-" + (i + 1) + ")";
}

// A small dot in the type's color, to put before its name. Decorative: the name says it.
function typeSwatch(type) {
    const swatch = element("span", "", "type-swatch");
    swatch.setAttribute("aria-hidden", "true");
    swatch.style.background = typeColor(type);
    return swatch;
}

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
    children.push(buildMaintenance(data.repository, files));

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
// GET /api/getcommits?repo=owner/repo (handleGetCommits in agentlens_server/core/endpoints.cpp):
//   { "complete": bool,
//     "files": { "<path>": { "complete": bool, "commits": [{ "sha": ..., "date": ... }, ...] }, ... } }
// A file's "complete" is false when it has more commits than were fetched.
// The request is sent each time the card is opened. File types come from the
// analysis (data.files), matched by path.

let maintenanceOpen = false;
let maintenanceRequest = 0;       // id of the latest request; older replies are ignored
let maintenanceTypes = new Map(); // path -> type, from the latest analysis

function buildMaintenance(repo, files) {
    maintenanceTypes = new Map(files.map((f) => [f.path, f.type || "Other"]));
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
        content = maintenanceContent(data);
    } catch (err) {
        content = [element("p", err.message, "analytics-note error")];
    }
    // A newer request (card reopened) or a new analysis replaced this one.
    if (request === maintenanceRequest && body.isConnected) body.replaceChildren(...content);
}

// With more than one type, a row of type filters, then the view of the chosen type
// (all files at first): see maintenanceView.
function maintenanceContent(data) {
    const { commits, byFile } = readCommits(data);
    if (byFile.length === 0) return [note("No agent configuration files to look at.")];
    if (commits.length === 0) {
        return [note("No commits found for the " + plural(byFile.length, "configuration file") + ".")];
    }

    const content = [];
    if (data.complete !== true) {
        content.push(note("Some files have more commits than were fetched, so older activity may be missing."));
    }

    // A file added after the analysis has no type yet: it goes under "Other".
    for (const f of byFile) f.type = maintenanceTypes.get(f.path) || "Other";
    // Every type's chart starts at the repository's first commit, so they can be compared.
    const from = Math.min(...commits.map((c) => c.date.getTime()));

    const view = document.createElement("div");
    view.className = "maintenance-view";
    const showType = (type) => view.replaceChildren(...maintenanceView(commits, byFile, type, from));

    const types = groupByType(byFile).map(([type, files]) => [type, files.length]);
    if (types.length > 1) content.push(typeFilter(types, byFile.length, showType));
    content.push(view);
    showType(null);
    return content;
}

// "All files 13 · Context 9 · Skill 4": one button per type, in the same order as the
// type tiles. The pressed one decides which files the whole view below counts.
function typeFilter(types, total, onChange) {
    const row = document.createElement("div");
    row.className = "type-filter";
    row.setAttribute("role", "group");
    row.setAttribute("aria-label", "Show the files of one type");

    const buttons = [];
    const add = (label, count, type) => {
        const button = document.createElement("button");
        button.type = "button";
        button.className = "type-filter-button";
        button.setAttribute("aria-pressed", String(type === null));
        if (type !== null) button.appendChild(typeSwatch(type));
        button.append(label, element("span", NUMBER.format(count), "type-filter-count"));
        button.addEventListener("click", () => {
            for (const b of buttons) b.setAttribute("aria-pressed", String(b === button));
            onChange(type);
        });
        buttons.push(button);
        row.appendChild(button);
    };
    add("All files", total, null);
    for (const [type, count] of types) add(type, count, type);
    return row;
}

// The files of one type (null for all): a summary, the commits-over-time chart, the
// activity grid (which is also the file list, with each file's total) and the chart
// as a table, all counting only those files. Picking a file in the grid shows that
// file in the chart and its table; picking it again, or "Show all ...", goes back.
function maintenanceView(allCommits, allFiles, type, from) {
    // Most commits first.
    const files = allFiles.filter((f) => type === null || f.type === type)
        .sort((a, b) => b.count - a.count || a.path.localeCompare(b.path));
    const inView = new Set(files.map((f) => f.path));

    // Each commit, keeping only the files in view; commits that changed none of them drop out.
    const commits = [];
    for (const commit of allCommits) {
        const paths = commit.paths.filter((p) => inView.has(p));
        if (paths.length > 0) commits.push({ date: commit.date, paths });
    }

    // The chart is drawn in the type's color, or the usual teal for all files.
    const scope = type === null ? { subject: "agent configuration files", all: "all files", color: "var(--chart-bar)" }
                                : { subject: type + " files", all: "all " + type + " files", color: typeColor(type) };
    if (commits.length === 0) {
        return [note("No commits found for the " + plural(files.length, type === null ? "file" : type + " file") + ".")];
    }

    const changes = commits.reduce((sum, c) => sum + c.paths.length, 0);
    const summary = note(plural(commits.length, "commit") + " changed " + scope.subject + " (" +
                         plural(changes, "file change") + ").");
    const periods = commitPeriods(commits, from);

    let selected = null;   // path of the file shown in the chart, null for all files in view
    const select = (path) => {
        selected = path === selected ? null : path;
        chart.setFile(selected);
        grid.setFile(selected);
        table.setFile(selected);
    };
    const chart = commitChart(periods, scope, () => select(null));
    const grid = activityGrid(periods, files, select, /*showTypes=*/type === null);
    const table = periodTable(periods, scope);

    return [summary, chart.element, grid.element, table.element];
}

// commits: one entry per commit ({ date, paths }), so a commit that changed several
// files counts once. byFile: per file, its commit count and latest commit date.
function readCommits(data) {
    const bySha = new Map();
    const byFile = [];
    const files = isObject(data.files) ? data.files : {};
    for (const [path, file] of Object.entries(files)) {
        const list = isObject(file) && Array.isArray(file.commits) ? file.commits : [];
        let count = 0;
        let last = null;
        for (const commit of list) {
            if (!isObject(commit) || typeof commit.sha !== "string") continue;
            const date = new Date(commit.date);
            if (Number.isNaN(date.getTime())) continue;

            count++;
            if (!last || date > last) last = date;
            const seen = bySha.get(commit.sha);
            if (seen) seen.paths.push(path);
            else bySha.set(commit.sha, { date, paths: [path] });
        }
        byFile.push({ path, count, last, complete: isObject(file) && file.complete === true });
    }
    return { commits: [...bySha.values()], byFile };
}

// ---- Commits over time -----------------------------------------------------------

const DAY_MS = 24 * 60 * 60 * 1000;
const UNIT_NAMES = { day: "Day", week: "Week", month: "Month" };
const SHORT_DATE = new Intl.DateTimeFormat(undefined, { month: "short", day: "numeric", timeZone: "UTC" });
const FULL_DATE = new Intl.DateTimeFormat(undefined, { year: "numeric", month: "short", day: "numeric", timeZone: "UTC" });
const SHORT_MONTH = new Intl.DateTimeFormat(undefined, { year: "2-digit", month: "short", timeZone: "UTC" });
const FULL_MONTH = new Intl.DateTimeFormat(undefined, { year: "numeric", month: "long", timeZone: "UTC" });

// Commits per day, week or month (whichever gives a readable number of points),
// from the first commit up to today. Periods without commits are kept as 0, so the
// line drops to zero instead of jumping over them. Each period also counts commits
// per file (files: path -> count) for the activity grid and a selected file's line.
// from (a time in ms), if given, is where the periods start instead of the first commit.
function commitPeriods(commits, from) {
    const dates = commits.map((c) => c.date.getTime());
    const first = from === undefined ? Math.min(...dates) : from;
    const end = Math.max(Date.now(), ...dates);
    const days = (end - first) / DAY_MS;
    const unit = days <= 45 ? "day" : days <= 400 ? "week" : "month";

    const last = periodStart(new Date(end), unit);
    let start = periodStart(new Date(first), unit);
    if (start.getTime() === last.getTime()) start = addPeriods(start, unit, -1);   // a line needs two points

    const periods = [];
    const byStart = new Map();
    for (let d = start; d <= last; d = addPeriods(d, unit, 1)) {
        const period = { start: d, commits: 0, changes: 0, files: new Map() };
        periods.push(period);
        byStart.set(d.getTime(), period);
    }
    for (const commit of commits) {
        const period = byStart.get(periodStart(commit.date, unit).getTime());
        period.commits++;
        period.changes += commit.paths.length;
        for (const path of commit.paths) period.files.set(path, (period.files.get(path) || 0) + 1);
    }
    return { unit, periods };
}

// Midnight UTC at the start of the date's day, week (Monday) or month.
function periodStart(date, unit) {
    const d = new Date(Date.UTC(date.getUTCFullYear(), date.getUTCMonth(), date.getUTCDate()));
    if (unit === "week") d.setUTCDate(d.getUTCDate() - ((d.getUTCDay() + 6) % 7));
    if (unit === "month") d.setUTCDate(1);
    return d;
}

function addPeriods(date, unit, n) {
    const d = new Date(date);
    if (unit === "month") d.setUTCMonth(d.getUTCMonth() + n);
    else d.setUTCDate(d.getUTCDate() + n * (unit === "week" ? 7 : 1));
    return d;
}

// "Week of Jul 7, 2026", "Jul 7, 2026" or "July 2026".
function periodLabel(start, unit, withWeekOf = true) {
    if (unit === "month") return FULL_MONTH.format(start);
    return (unit === "week" && withWeekOf ? "Week of " : "") + FULL_DATE.format(start);
}

function tickLabel(start, unit) {
    return unit === "month" ? SHORT_MONTH.format(start) : SHORT_DATE.format(start);
}

// Gridline spacing 1, 2, 5, 10, 20, 50, ... giving at most 4 steps above 0.
function tickStep(max) {
    let step = 1;
    for (let i = 1; max / step > 4; i++) step = [1, 2, 5][i % 3] * 10 ** Math.floor(i / 3);
    return step;
}

const LINE_CHART = { height: 170, top: 18, right: 14, bottom: 24, left: 30 };

// A line of commits per period, with a 10% area wash under it and its peak labeled.
// With a file selected (setFile), the line is that file's commits and all the files in
// scope become a gray line behind it, on the same axis, with a legend naming both.
// scope: { subject, all, color }, e.g. { subject: "Skill files", all: "all Skill files",
// color: "var(--type-4)" }; the color is the line's, set as --series on the figure.
// Hover (or focus and the arrow keys) moves a crosshair that snaps to the nearest
// period and shows its numbers. The SVG is redrawn at the plot's pixel width, so
// text and lines keep their size when the window is resized.
// Returns { element, setFile }; onShowAll is called by the legend's "Show all files".
function commitChart({ unit, periods }, scope, onShowAll) {
    const n = periods.length;
    const unitName = UNIT_NAMES[unit].toLowerCase();

    const figure = document.createElement("figure");
    figure.className = "line-chart";
    figure.style.setProperty("--series", scope.color);
    const legend = document.createElement("div");
    legend.className = "line-legend";
    legend.hidden = true;
    const plot = document.createElement("div");
    plot.className = "line-plot";
    plot.tabIndex = 0;
    plot.setAttribute("role", "group");
    const svg = svgElement("svg", { "aria-hidden": "true" });
    const tip = element("div", "", "line-tooltip");
    tip.setAttribute("role", "status");
    tip.hidden = true;
    plot.append(svg, tip);
    const caption = element("figcaption", "", "chart-caption");
    figure.append(legend, plot, caption);

    const { height, top, right, bottom, left } = LINE_CHART;
    // The axis always fits all files, so it doesn't jump when a file is picked.
    const totalMax = periods.reduce((m, p) => Math.max(m, p.commits), 0);
    const step = tickStep(totalMax);
    const yMax = Math.max(step, Math.ceil(totalMax / step) * step);
    let width = 0;
    let active = -1;   // period under the crosshair, -1 for none
    let file = null;   // selected file's path, null for all files

    const valueAt = (p) => (file === null ? p.commits : p.files.get(file) || 0);
    const xAt = (i) => left + (i * (width - left - right)) / (n - 1);
    const yAt = (v) => top + (1 - v / yMax) * (height - top - bottom);
    const crisp = (v) => Math.round(v) + 0.5;   // 1px lines on the pixel grid
    const pointsOf = (value) => periods.map((p, i) => xAt(i).toFixed(1) + "," + yAt(value(p)).toFixed(1)).join("L");

    function draw() {
        svg.setAttribute("width", width);
        svg.setAttribute("height", height);
        svg.setAttribute("viewBox", "0 0 " + width + " " + height);
        svg.replaceChildren();

        for (let v = 0; v <= yMax; v += step) {
            const y = crisp(yAt(v));
            svg.append(svgElement("line", { x1: left, x2: width - right, y1: y, y2: y, class: "line-grid" }),
                       svgElement("text", { x: left - 6, y, dy: "0.32em", "text-anchor": "end", class: "line-tick" },
                                  NUMBER.format(v)));
        }
        // About one date label per 72px.
        const every = Math.ceil(n / Math.max(2, Math.floor((width - left - right) / 72)));
        for (let i = 0; i < n; i += every) {
            const x = xAt(i);
            const anchor = x > width - right - 24 ? "end" : "middle";
            svg.appendChild(svgElement("text", { x, y: height - 6, "text-anchor": anchor, class: "line-tick" },
                                       tickLabel(periods[i].start, unit)));
        }

        if (active >= 0) {
            const x = crisp(xAt(active));
            svg.appendChild(svgElement("line", { x1: x, x2: x, y1: top, y2: height - bottom, class: "line-crosshair" }));
        }

        if (file !== null) svg.appendChild(svgElement("path", { d: "M" + pointsOf((p) => p.commits), class: "line-path context" }));
        const points = pointsOf(valueAt);
        const base = yAt(0).toFixed(1);
        svg.append(
            svgElement("path", { d: "M" + points + "L" + xAt(n - 1).toFixed(1) + "," + base +
                                    "L" + xAt(0).toFixed(1) + "," + base + "Z", class: "line-area" }),
            svgElement("path", { d: "M" + points, class: "line-path" }));

        const max = periods.reduce((m, p) => Math.max(m, valueAt(p)), 0);
        if (max > 0) {
            const peak = periods.findIndex((p) => valueAt(p) === max);
            svg.append(svgElement("circle", { cx: xAt(peak), cy: yAt(max), r: 4, class: "line-dot" }),
                       peakLabel(peak, max));
        }
        if (active >= 0) {
            const p = periods[active];
            if (file !== null) {
                svg.appendChild(svgElement("circle", { cx: xAt(active), cy: yAt(p.commits), r: 4, class: "line-dot context" }));
            }
            svg.appendChild(svgElement("circle", { cx: xAt(active), cy: yAt(valueAt(p)), r: 4, class: "line-dot" }));
        }
    }

    // The peak's value: above its dot, or beside it at either end of the line, where
    // a label above would run into the y-axis numbers or off the chart.
    function peakLabel(peak, max) {
        const x = xAt(peak);
        const y = yAt(max);
        const text = NUMBER.format(max);
        if (peak === 0) return svgElement("text", { x: x + 8, y, dy: "0.32em", class: "line-label" }, text);
        if (peak === n - 1) {
            return svgElement("text", { x: x - 8, y, dy: "0.32em", "text-anchor": "end", class: "line-label" }, text);
        }
        return svgElement("text", { x, y: y - 9, "text-anchor": "middle", class: "line-label" }, text);
    }

    // Values first, then what they're for. Placed beside the crosshair, on whichever side has room.
    function showTip() {
        tip.hidden = active < 0;
        if (active < 0) return;
        const p = periods[active];
        if (file === null) {
            tip.replaceChildren(element("strong", plural(p.commits, "commit")));
            if (p.commits > 0) tip.appendChild(element("span", plural(p.changes, "file change")));
        } else {
            tip.replaceChildren(keyedValue("", plural(valueAt(p), "commit"), file),
                                keyedValue("context", plural(p.commits, "commit"), scope.all));
        }
        tip.appendChild(element("span", periodLabel(p.start, unit)));

        const x = xAt(active);
        const w = tip.offsetWidth;
        tip.style.left = (x + 10 + w <= width ? x + 10 : Math.max(0, x - 10 - w)) + "px";
    }

    function setActive(i) {
        if (i === active) return;
        active = i;
        draw();
        showTip();
    }

    function setFile(path) {
        file = path;
        legend.hidden = file === null;
        if (file !== null) {
            const showAll = element("button", "Show " + scope.all, "text-button");
            showAll.type = "button";
            showAll.addEventListener("click", onShowAll);
            legend.replaceChildren(keyedValue("", "", file), keyedValue("context", "", capitalize(scope.all)), showAll);
        }
        const what = file === null ? scope.subject : file;
        caption.textContent = "Commits per " + unitName + " that changed " + what +
            (file === null ? "" : " (gray: " + scope.all + ")") + ", up to today";
        plot.setAttribute("aria-label", "Commits per " + unitName + " to " + what + ". Use the arrow keys to read each " +
                          unitName + "; the table below lists them too.");
        if (width > 0) {
            draw();
            showTip();
        }
    }

    plot.addEventListener("pointermove", (event) => {
        if (width === 0) return;   // not laid out yet
        const rect = plot.getBoundingClientRect();
        const i = Math.round(((event.clientX - rect.left - left) / (width - left - right)) * (n - 1));
        setActive(Math.min(n - 1, Math.max(0, i)));
    });
    plot.addEventListener("pointerleave", () => {
        if (document.activeElement !== plot) setActive(-1);
    });
    plot.addEventListener("focus", () => {
        if (active < 0) setActive(periods.map((p) => valueAt(p) > 0).lastIndexOf(true));
    });
    plot.addEventListener("blur", () => setActive(-1));
    plot.addEventListener("keydown", (event) => {
        const moves = { ArrowLeft: -1, ArrowRight: 1, Home: -n, End: n };
        if (!(event.key in moves)) return;
        event.preventDefault();
        setActive(Math.min(n - 1, Math.max(0, Math.max(active, 0) + moves[event.key])));
    });

    // Fires once the figure is on the page, then on every resize.
    new ResizeObserver((entries) => {
        const w = Math.floor(entries[0].contentRect.width);
        if (w > 0 && w !== width) {
            width = w;
            draw();
            showTip();
        }
    }).observe(plot);

    setFile(null);
    return { element: figure, setFile };
}

// A short line in the series' color, then a value (bold, if any) and a name.
// keyClass "context" is the gray all-files line.
function keyedValue(keyClass, value, name) {
    const row = element("span", "", "keyed");
    const key = element("span", "", "line-key" + (keyClass ? " " + keyClass : ""));
    row.appendChild(key);
    if (value) row.appendChild(element("strong", value));
    row.appendChild(element("span", name, "keyed-name"));
    return row;
}

// ---- Activity by file --------------------------------------------------------------

const GRID_ROWS = 5;         // files shown before the grid scrolls
const ACTIVITY_LEVELS = 4;   // shades of teal for 1 or more commits

// One row per file: its path, one square per period (darker for more commits, like a
// contribution calendar) and its total commits, "12+" when it has more commits than
// were fetched. Each row is a button that shows its file in the chart. The shades only
// repeat numbers the chart and its table give, so color is never the only way to read
// them. With showTypes, each file name starts with its type's dot (and the type is in
// the row's tooltip). Returns { element, setFile }.
function activityGrid({ unit, periods }, files, onSelect, showTypes) {
    const n = periods.length;
    let max = 0;
    for (const p of periods) for (const count of p.files.values()) max = Math.max(max, count);
    // Up to 4 commits in a square: one shade per count. Past that, four equal ranges up to the busiest square.
    const levelOf = (count) => (count === 0 ? 0 : max <= ACTIVITY_LEVELS ? count
                                                : Math.ceil((ACTIVITY_LEVELS * count) / max));

    const section = document.createElement("div");
    section.className = "activity";
    section.style.setProperty("--periods", n);

    const head = document.createElement("div");
    head.className = "activity-head";
    head.append(element("p", "Activity by file (" + plural(files.length, "file") + "): pick one to see it in the chart",
                        "table-caption"),
                activityScale(max));

    // Column headings, outside the scrolling box so they stay put.
    const headings = document.createElement("div");
    headings.className = "activity-headings";
    headings.setAttribute("aria-hidden", "true");
    headings.append(element("span", "File"), element("span", ""), element("span", "Commits", "activity-count"));

    const rows = document.createElement("div");
    rows.className = "activity-rows";
    const buttons = new Map();
    for (const f of files) {
        const row = document.createElement("button");
        row.type = "button";
        row.className = "activity-row";
        const total = NUMBER.format(f.count) + (f.complete ? "" : "+");
        const lastChange = f.last ? "last changed " + FULL_DATE.format(f.last) : "no commits";
        row.title = f.path + (showTypes ? " (" + f.type + ")" : "") + "\n" +
                    plural(f.count, "commit") + (f.complete ? "" : " or more") + ", " + lastChange;
        row.setAttribute("aria-pressed", "false");
        row.setAttribute("aria-label", f.path + ", " + total + (f.count === 1 && f.complete ? " commit, " : " commits, ") +
                         lastChange + ": show it in the chart");

        const cells = document.createElement("span");
        cells.className = "activity-cells";
        cells.setAttribute("aria-hidden", "true");
        for (const p of periods) {
            const count = p.files.get(f.path) || 0;
            const square = element("span", "", "activity-cell l" + levelOf(count));
            square.title = f.path + "\n" + periodLabel(p.start, unit) + ": " + plural(count, "commit");
            cells.appendChild(square);
        }
        const name = element("span", "", "activity-file");
        if (showTypes) name.appendChild(typeSwatch(f.type));
        name.appendChild(wrappingPath(f.path));
        row.append(name, cells, element("span", total, "activity-count"));
        row.addEventListener("click", () => onSelect(f.path));
        rows.appendChild(row);
        buttons.set(f.path, row);
    }

    // Dates under the squares: about one per 72px, none so close to the end that it
    // overflows. Redrawn when the width changes, so they never run into each other.
    const axis = document.createElement("div");
    axis.className = "activity-axis";
    axis.setAttribute("aria-hidden", "true");
    const ticks = element("span", "", "activity-ticks");
    let tickWidth = 0;
    new ResizeObserver((entries) => {
        const w = Math.floor(entries[0].contentRect.width);
        if (w === 0 || w === tickWidth) return;
        tickWidth = w;
        const every = Math.ceil(n / Math.max(2, Math.floor(w / 72)));
        ticks.replaceChildren();
        for (let i = 0; i <= n - Math.ceil(every / 2); i += every) {
            const tick = element("span", tickLabel(periods[i].start, unit), "activity-tick");
            tick.style.gridColumn = String(i + 1);
            ticks.appendChild(tick);
        }
    }).observe(ticks);
    axis.append(element("span", ""), ticks, element("span", ""));

    section.append(head, headings, scrollAfterRows(rows, rows.children, GRID_ROWS), axis);

    function setFile(path) {
        for (const [p, row] of buttons) row.setAttribute("aria-pressed", String(p === path));
    }
    return { element: section, setFile };
}

// The path with a line-break opportunity after each "/", so long paths wrap between
// folders rather than mid-word (a single very long name still breaks where it must).
function wrappingPath(path) {
    const name = element("span", "", "activity-name");
    path.split("/").forEach((part, i, parts) => {
        const last = i === parts.length - 1;
        name.append(last ? part : part + "/");
        if (!last) name.appendChild(document.createElement("wbr"));
    });
    return name;
}

// "Less ▢▢▢▢▢ More", with what each shade means as a tooltip.
function activityScale(max) {
    const scale = element("span", "", "activity-scale");
    scale.setAttribute("aria-hidden", "true");
    scale.appendChild(element("span", "Less"));
    for (let level = 0; level <= Math.min(max, ACTIVITY_LEVELS); level++) {
        const swatch = element("span", "", "activity-cell l" + level);
        if (level === 0) swatch.title = "No commits";
        else if (max <= ACTIVITY_LEVELS) swatch.title = plural(level, "commit");
        else {
            const from = Math.floor((max * (level - 1)) / ACTIVITY_LEVELS) + 1;
            const to = Math.floor((max * level) / ACTIVITY_LEVELS);
            swatch.title = from === to ? plural(to, "commit") : from + "–" + to + " commits";
        }
        scale.appendChild(swatch);
    }
    scale.appendChild(element("span", "More"));
    return scale;
}

// ---- Tables ------------------------------------------------------------------------

const TABLE_ROWS = 5;   // rows shown before a table scrolls

// The chart's numbers, newest first, inside a closed <details>. With a file selected
// (setFile), the columns are that file's commits and the commits of all files in scope.
function periodTable({ unit, periods }, scope) {
    const details = document.createElement("details");
    details.className = "chart-data";
    const summary = element("summary", "Show the chart as a table");
    const name = UNIT_NAMES[unit];

    function setFile(file) {
        const table = statsTable(file === null ? [name, "Commits", "File changes"]
                                               : [name, "This file", capitalize(scope.all)]);
        for (const p of periods.filter((p) => p.commits > 0).reverse()) {
            const values = file === null ? [p.commits, p.changes] : [p.files.get(file) || 0, p.commits];
            table.tBodies[0].appendChild(statRow(periodLabel(p.start, unit, false),
                ...values.map((v) => cell(NUMBER.format(v)))));
        }
        const caption = (file === null ? "" : "Commits to " + file + " and to " + scope.all + ". ") +
                        name + "s with no commits are left out.";
        details.replaceChildren(summary, element("p", caption, "table-caption"),
                                scrollAfterRows(table, table.tBodies[0].rows, TABLE_ROWS));
    }

    setFile(null);
    return { element: details, setFile };
}

// Wraps content in a box that shows its first `rows` rows (from rowList), plus half of
// the next one so it's clear there is more to scroll to. Measured rather than fixed,
// because long paths wrap onto several lines; re-measured when the content resizes.
function scrollAfterRows(content, rowList, rows) {
    const box = document.createElement("div");
    box.className = "table-scroll";
    box.appendChild(content);
    if (rowList.length <= rows) return box;

    new ResizeObserver(() => {
        const last = rowList[rows - 1];
        const next = rowList[rows];
        if (last.offsetHeight === 0) return;   // inside a closed <details>: measured once opened
        box.style.maxHeight = last.offsetTop + last.offsetHeight + next.offsetHeight / 2 + "px";
    }).observe(content);
    return box;
}

// An SVG element with the given attributes, and its text set with textContent.
function svgElement(tag, attributes, text) {
    const el = document.createElementNS("http://www.w3.org/2000/svg", tag);
    for (const [name, value] of Object.entries(attributes)) el.setAttribute(name, value);
    if (text !== undefined) el.textContent = text;
    return el;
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
        name.append(typeSwatch(type), type, meter(typeFiles.length / fileCount, typeColor(type)));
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
// color, if given, fills it (a type's color) on a neutral track.
function meter(fraction, color) {
    const track = element("span", "", color ? "meter typed" : "meter");
    track.setAttribute("aria-hidden", "true");
    const fill = element("span", "", "meter-fill");
    fill.style.width = Math.min(100, Math.max(0, 100 * fraction)) + "%";
    if (color) fill.style.background = color;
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
    tile.style.setProperty("--type-color", typeColor(type));   // top border and charts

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
    const title = document.createElement("h3");
    title.append(typeSwatch(type), type);
    header.append(title, actions);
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

function capitalize(text) {
    return text.charAt(0).toUpperCase() + text.slice(1);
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
