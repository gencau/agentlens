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
    // Typing again shows the suggestions that an analysis hid (see the submit handler).
    if (!input.hasAttribute("list")) input.setAttribute("list", suggestions.id);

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

let backgroundScan = null;

form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (button.disabled) return;  // an analysis is already running
    const repo = input.value.trim();

    // A suggestion list still loading keeps loading, but it must not pop open over the
    // results: the field is unlinked from it until the user types again.
    input.removeAttribute("list");

    backgroundScan?.abort();
    codeEvolution.scan?.abort();
    historyScan?.abort();
    button.disabled = true;
    results.replaceChildren(waiting("Analyzing " + repo + "… A large repository can take a while the first time.", false));
    try {
        const data = await getJson("/api/analyze?repo=" + encodeURIComponent(repo) + "&preview=1");
        const notice = showResults(data);
        if (data.complete === false) continueAnalysis(data, notice);
    } catch (err) {
        showError(err.message);
    } finally {
        button.disabled = false;
    }
});

// Fetch one batch at a time for the commit shown on screen.
async function finishScan(data, signal, update) {
    const url = "/api/analyze?repo=" + encodeURIComponent(data.repository) + "&sha=" + encodeURIComponent(data.sha);
    let directories = 0;
    while (!signal.aborted) {
        const next = await getJson(url, signal);
        if (signal.aborted) return;
        if (next.repository !== data.repository || next.sha !== data.sha) {
            throw new Error("The server returned a different repository or commit.");
        }
        if (next.complete === true) return { ...next, branch: data.branch };
        if (!Number.isInteger(next.directories) || next.directories <= directories) {
            throw new Error("The scan stopped making progress.");
        }
        directories = next.directories;
        update(directories);
    }
}

async function continueAnalysis(data, notice) {
    const scan = new AbortController();
    backgroundScan = scan;
    const message = element("span", "Partial results. Scanning remaining directories in the background…");
    message.setAttribute("role", "status");
    const elapsed = element("span", "");
    elapsed.setAttribute("aria-hidden", "true");
    const started = Date.now();
    const timer = setInterval(() => {
        elapsed.textContent = " " + Math.floor((Date.now() - started) / 1000) + "s";
    }, 1000);
    const stop = element("button", "Stop", "text-button");
    stop.type = "button";
    stop.addEventListener("click", () => scan.abort());
    notice.replaceChildren(message, elapsed, " · ", stop);

    let problem = "";
    try {
        const complete = await finishScan(data, scan.signal, (count) => {
            message.textContent = "Partial results. Scanning in the background… " + count.toLocaleString() + " directory listings checked.";
        });
        if (complete && notice.isConnected) {
            showResults(complete, true);
            return;
        }
    } catch (err) {
        problem = err.message;
    } finally {
        clearInterval(timer);
        if (backgroundScan === scan) backgroundScan = null;
    }
    if (!notice.isConnected) return;
    message.textContent = scan.signal.aborted ? "Scan stopped. Showing partial results." : "Showing partial results. " + problem;
    const retry = element("button", scan.signal.aborted ? "Resume" : "Try again", "text-button");
    retry.type = "button";
    retry.addEventListener("click", () => continueAnalysis(data, notice));
    notice.replaceChildren(message, " ", retry);
}

// GETs a JSON reply. Throws an Error with a message fit for display on failure.
async function getJson(url, signal) {
    let response;
    try {
        response = await fetch(url, { signal });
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

// The animated agent and a line saying what we are waiting for. "small" is for the tabs.
function waiting(text, small) {
    const box = document.createElement("div");
    box.className = small ? "waiting small" : "waiting message";
    box.setAttribute("role", "status");
    box.append(waitingAgent(), element("p", text, "waiting-text"));
    return box;
}

// A small robot that walks in from the left, stops at each of three files and bends over it
// to look through a magnifying glass (the file lights up), then walks out on the right.
// Decorative: the text next to it says what is happening.
function waitingAgent() {
    const svg = svgElement("svg", { class: "waiting-agent", viewBox: "0 0 160 64", width: 160, height: 64,
                                    "aria-hidden": "true" });
    svg.appendChild(svgElement("line", { x1: 0, y1: 60.5, x2: 160, y2: 60.5, class: "waiting-ground" }));

    // Files standing on the ground, their centers 45 apart: x = 41, 86, 131.
    for (let i = 0; i < 3; i++) {
        const x = 30 + i * 45;
        const file = svgElement("g", { class: "waiting-file file-" + i });
        file.appendChild(svgElement("rect", { x: x, y: 32, width: 22, height: 28, rx: 2.5, class: "waiting-card" }));
        for (let line = 0; line < 3; line++) {
            const width = line === 2 ? 8 : 14;
            file.appendChild(svgElement("rect", { x: x + 4, y: 38 + line * 6, width: width, height: 2, rx: 1,
                                                  class: "waiting-line" }));
        }
        svg.appendChild(file);
    }

    // The robot, facing right. Its glass is centered at x = 24, so it is over a file when the
    // walker is moved by (file center - 24).
    // The upper body (body, head and arm) bends forward around the hips, at (8.5, 47).
    const walker = svgElement("g", { class: "waiting-walker" });
    const robot = svgElement("g", { class: "waiting-robot" });
    robot.append(
        svgElement("line", { x1: 6, y1: 47, x2: 6, y2: 59, class: "waiting-stroke waiting-leg leg-back" }),
        svgElement("line", { x1: 11, y1: 47, x2: 11, y2: 59, class: "waiting-stroke waiting-leg leg-front" }));
    // The arm is drawn first, so the glass is behind the head: on the far side, facing the file.
    const arm = svgElement("g", { class: "waiting-arm" });
    arm.append(svgElement("line", { x1: 13, y1: 40, x2: 19.5, y2: 38, class: "waiting-stroke" }),
               svgElement("circle", { cx: 24, cy: 35, r: 5.5, class: "waiting-glass" }));
    const upper = svgElement("g", { class: "waiting-upper" });
    upper.append(
        arm,
        svgElement("rect", { x: 2, y: 34, width: 13, height: 14, rx: 3, class: "waiting-face" }),
        svgElement("line", { x1: 8, y1: 15, x2: 8, y2: 20, class: "waiting-stroke" }),
        svgElement("circle", { cx: 8, cy: 14, r: 1.8, class: "waiting-antenna" }),
        svgElement("rect", { x: 0, y: 20, width: 17, height: 14, rx: 4, class: "waiting-face" }),
        svgElement("rect", { x: 8, y: 24.5, width: 2.2, height: 3.5, rx: 1.1, class: "waiting-eye" }),
        svgElement("rect", { x: 12.5, y: 24.5, width: 2.2, height: 3.5, rx: 1.1, class: "waiting-eye" }));
    robot.appendChild(upper);
    walker.appendChild(robot);
    svg.appendChild(walker);
    return svg;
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

// The commit the shown results are about (from /api/analyze). The other requests send it
// back: the branch may have moved on since, and they must describe the same files.
let analyzed = { repo: "", sha: "" };

// "repo=owner%2Frepo&sha=<commit>", or just the repo when its commit isn't known.
function repoQuery(repo) {
    const sha = analyzed.repo === repo ? analyzed.sha : "";
    return "repo=" + encodeURIComponent(repo) + (sha ? "&sha=" + encodeURIComponent(sha) : "");
}

function showResults(data, refresh = false) {
    codeEvolution.scan?.abort();
    analyzed = { repo: data.repository || "", sha: typeof data.sha === "string" ? data.sha : "",
                 partial: data.complete === false };
    const files = data.files || [];
    const groups = groupByType(files);
    const analytics = isObject(data.analytics) ? data.analytics : {};

    // Each analysis starts with both cards closed and on their first tab. Reset before the
    // summary is built, since its buttons show maintenanceOpen and analyticsOpen.
    if (!refresh) {
        analyticsOpen = false;
        maintenanceOpen = false;
        maintenanceTab = 0;
        analyticsTab = 0;
    }
    commitsInFlight = null;
    const children = [buildSummary(data, files)];
    const notice = element("div", "", "notice");
    if (data.complete === false) children.push(notice);
    if (refresh) {
        notice.setAttribute("role", "status");
        notice.textContent = "Scan complete. Results now include the full file list.";
        children.push(notice);
    }

    children.push(buildAnalytics(analytics, files, groups, data.repository, data.branch));
    children.push(buildMaintenance(data.repository, files));

    if (files.length === 0) {
        children.push(element("p", data.complete === false ? "No agent configuration files found so far." :
            "No agent configuration files found.", "message"));
    } else {
        const tiles = document.createElement("div");
        tiles.className = "tiles";
        for (const [type, typeFiles] of groups) {
            tiles.appendChild(buildTile(type, typeFiles, typeAnalytics(analytics, type)));
        }
        children.push(tiles);
    }

    results.replaceChildren(...children);
    if (refresh && analyticsOpen) loadAnalyticsTab(analyticsTab);
    if (refresh && maintenanceOpen) loadMaintenance(data.repository);
    return notice;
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

    // The agents get a line of their own under the name, then the list a chip opens.
    const agents = agentChips(files);
    if (agents) summary.append(agents.rows, agents.panel);
    return summary;
}

// Same order as the server's Agent bits (config_types.h).
const AGENT_ORDER = ["Claude", "Codex", "Gemini", "Copilot", "Cursor"];

// One chip per agent the repo uses, counting every file that agent loads. An agent is
// "used" when at least one file is in its own format (written_for): most agents can read
// CLAUDE.md or AGENTS.md, so that alone doesn't say anything. Its files are its own ones
// plus shared ones: written for another agent, or in a shared format no single agent owns
// (AGENTS.md, .agents/skills, .mcp.json, ...). A repo with only such files gets one "Shared format"
// chip instead. Each chip is a button that lists its files in a panel below the summary;
// pressing it again closes the list. Returns {rows, panel}, or null when no file lists
// agents (an older snapshot).
function agentChips(files) {
    const own = new Map();      // agent -> files in its own format
    const shared = new Map();   // agent -> other files it loads too
    const standard = [];
    for (const file of files) {
        const forAgents = Array.isArray(file.written_for) ? file.written_for : [];
        const readBy = Array.isArray(file.read_by) ? file.read_by : [];
        if (readBy.length === 0) continue;
        if (forAgents.length === 0) standard.push(file);
        for (const agent of forAgents) addTo(own, agent, file);
        for (const agent of readBy) {
            if (!forAgents.includes(agent)) addTo(shared, agent, file);
        }
    }
    if (own.size === 0 && standard.length === 0) return null;

    const panel = document.createElement("section");
    panel.className = "agent-files";
    panel.id = "agent-files";
    panel.hidden = true;

    // The pressed chip, if any. Only one list is open at a time.
    let pressed = null;
    function toggle(chip, title, sections) {
        if (pressed) pressed.setAttribute("aria-pressed", "false");
        if (pressed === chip) {
            pressed = null;
            panel.hidden = true;
            panel.replaceChildren();
            return;
        }
        pressed = chip;
        chip.setAttribute("aria-pressed", "true");
        panel.replaceChildren(...agentFileList(title, sections, () => {
            toggle(chip);      // pressing the open chip again closes the list
            chip.focus();
        }));
        panel.hidden = false;
    }

    const rows = document.createElement("div");
    rows.className = "agent-rows";
    const row = agentRow();
    rows.appendChild(row);

    if (own.size === 0) {
        row.append(agentChip("Shared format", standard.length, null, null,
                       plural(standard.length, "file") + " in a shared format read by several agents " +
                       "(AGENTS.md, .agents/skills, .mcp.json, ...)",
                       (chip) => toggle(chip, "Shared format", [{ heading: "", files: standard }])),
                   element("span", "No agent-specific files", "agent-note"));
        return { rows, panel };
    }

    // Most files in its own format first: the repo's main agent leads. sort() keeps
    // AGENT_ORDER for agents with the same number.
    const agents = inAgentOrder(own).sort((a, b) => b[1].length - a[1].length);
    for (const [agent, ownFiles] of agents) {
        const sharedFiles = shared.get(agent) || [];
        const loads = ownFiles.length + sharedFiles.length;
        row.appendChild(agentChip(agent, loads, ownFiles.length, sharedFiles.length,
            agent + " loads " + plural(loads, "file") + ": " + ownFiles.length + " in its own format, " +
            sharedFiles.length + " written for other agents or in a shared format",
            (chip) => toggle(chip, "Loaded by " + agent, [
                { heading: "Own format", files: ownFiles },
                { heading: "Shared", files: sharedFiles },
            ])));
    }
    return { rows, panel };
}

function addTo(map, key, value) {
    if (!map.has(key)) map.set(key, []);
    map.get(key).push(value);
}

// The agents line, starting with its label: the agent icon and "Agents".
function agentRow() {
    const row = document.createElement("div");
    row.className = "chips agent-chips";
    const label = document.createElement("span");
    label.className = "agents-label";
    label.append(icon("icon-agent"), "Agents");
    row.appendChild(label);
    return row;
}

// "Cursor  13 files  1 own · 12 shared", with a bar under it: own files (dark) against
// shared ones (light). own and shared are null for "Shared format", which has neither.
function agentChip(label, total, own, shared, title, onClick) {
    const chip = document.createElement("button");
    chip.type = "button";
    chip.className = "agent-chip";
    chip.title = title + ". Show them";
    chip.setAttribute("aria-pressed", "false");
    chip.setAttribute("aria-controls", "agent-files");

    const line = document.createElement("span");
    line.className = "agent-chip-line";
    line.append(element("span", label, "agent-chip-name"),
                element("span", plural(total, "file"), "agent-chip-count"));
    if (shared > 0) line.appendChild(element("span", own + " own · " + shared + " shared", "agent-chip-detail"));
    chip.appendChild(line);

    if (own !== null) chip.appendChild(ownSharedBar(own, shared));
    chip.addEventListener("click", () => onClick(chip));
    return chip;
}

// Two segments as long as their counts. The chip's text already gives the numbers,
// so screen readers skip it.
function ownSharedBar(own, shared) {
    const bar = document.createElement("span");
    bar.className = "agent-bar";
    bar.setAttribute("aria-hidden", "true");
    for (const [count, kind] of [[own, "own"], [shared, "shared"]]) {
        if (count === 0) continue;
        const segment = document.createElement("span");
        segment.className = "agent-bar-" + kind;
        segment.style.flexGrow = String(count);
        bar.appendChild(segment);
    }
    return bar;
}

// The panel's content: a heading with a close button, then each section ("Own format",
// "Shared") with its files by type. A shared file also says whose format it is
// ("Context · Claude"). Empty sections are left out. Long lists scroll after 8 rows.
function agentFileList(title, sections, onClose) {
    const header = document.createElement("div");
    header.className = "agent-files-header";
    const close = document.createElement("button");
    close.type = "button";
    close.className = "icon-button";
    close.setAttribute("aria-label", "Close the list");
    close.title = "Close";
    close.appendChild(icon("icon-close"));
    close.addEventListener("click", onClose);
    let total = 0;
    for (const section of sections) total += section.files.length;
    header.append(element("h3", title + " · " + plural(total, "file")), close);

    const list = document.createElement("ul");
    list.className = "agent-file-list";
    const items = [];
    for (const section of sections) {
        if (section.files.length === 0) continue;
        if (section.heading) {
            const heading = element("li", section.heading + " · " + section.files.length, "agent-file-group");
            list.appendChild(heading);
            items.push(heading);
        }
        for (const [type, typeFiles] of groupByType([...section.files])) {
            for (const file of typeFiles) {
                const item = document.createElement("li");
                item.append(typeSwatch(type), pathLink(file), element("span", type + ownerOf(file, section), "agent-file-type"));
                list.appendChild(item);
                items.push(item);
            }
        }
    }
    return [header, scrollAfterRows(list, items, 8)];
}

// " · Claude" or " · shared format" for a shared file; nothing in other sections.
function ownerOf(file, section) {
    if (section.heading !== "Shared") return "";
    const forAgents = Array.isArray(file.written_for) ? file.written_for : [];
    return " · " + (forAgents.length > 0 ? forAgents.join(", ") : "shared format");
}

// The map's entries in AGENT_ORDER, then any agent the page doesn't know, alphabetically.
function inAgentOrder(map) {
    const known = AGENT_ORDER.filter((agent) => map.has(agent));
    const others = [...map.keys()].filter((agent) => !AGENT_ORDER.includes(agent)).sort();
    return [...known, ...others].map((agent) => [agent, map.get(agent)]);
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
// GET /api/getcommits?repo=owner/repo&sha=<commit> (handleGetCommits in agentlens_server/handlers/commits_handler.cpp):
//   { "complete": bool,
//     "files": { "<path>": { "status": ..., "complete": bool, "commits": [{ "sha": ..., "date": ... }, ...] }, ... } }
// A file's "complete" is false when it has more commits than were fetched. Its status says
// why: "truncated" (we stop after a set number of pages) or "interrupted" (GitHub stopped
// answering; the server fetches it again on the next request).
// The request is sent each time the card is opened (see getCommits). File types come
// from the analysis (data.files), matched by path.

// GET /api/getcommits for a repo. While a request for the same repo is still on its way,
// it is shared: the Maintenance card and the Timeline tab can both ask, and the server
// fetches the history from GitHub only once. Once it has answered, the next call sends a
// new request (which picks up a history that was interrupted before).
// Neither caller changes the reply, so sharing the same object is safe.
let commitsInFlight = null;   // { query, promise }

function getCommits(repo) {
    const query = repoQuery(repo);   // the same repo at another commit is another request
    if (commitsInFlight && commitsInFlight.query === query) return commitsInFlight.promise;

    const entry = { query, promise: getJson("/api/getcommits?" + query) };
    commitsInFlight = entry;
    const done = () => {
        if (commitsInFlight === entry) commitsInFlight = null;
    };
    entry.promise.then(done, done);
    return entry.promise;
}

let historyScan = null;
let maintenanceOpen = false;
let maintenanceTab = 0;           // 0: Commits, 1: Context file co-evolution, 2: Code co-evolution,
                                  // 3: References, 4: Permission history. Reset for each analysis.
let maintenanceRequest = 0;       // id of the latest request; older replies are ignored
let maintenanceTypes = new Map(); // path -> type, from the latest analysis
let maintenanceFiles = new Map(); // path -> file (with its GitHub link), from the latest analysis

function buildMaintenance(repo, files) {
    maintenanceTypes = new Map(files.map((f) => [f.path, f.type || "Other"]));
    maintenanceFiles = new Map(files.map((f) => [f.path, f]));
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
    else {
        historyScan?.abort();
        codeEvolution.scan?.abort();
    }
}

async function loadMaintenance(repo) {
    const body = document.getElementById("maintenance-body");
    if (!body) return;
    historyScan?.abort();
    codeEvolution.scan?.abort();
    const request = ++maintenanceRequest;
    body.replaceChildren(waiting("Loading commits for " + repo + "…", true));

    let content;
    try {
        const data = await getCommits(repo);
        if (request !== maintenanceRequest || !body.isConnected) return;
        content = maintenanceContent(data, repo);
    } catch (err) {
        content = [element("p", err.message, "analytics-note error")];
    }
    // A newer request (card reopened) or a new analysis replaced this one.
    if (request === maintenanceRequest && body.isConnected) body.replaceChildren(...content);
}

// Notes about missing history, then the maintenance tabs.
function maintenanceContent(data, repo) {
    const { commits, byFile } = readCommits(data);
    if (byFile.length === 0) return [note("No agent configuration files to look at.")];
    if (commits.length === 0) {
        return [note("No commits found for the " + plural(byFile.length, "configuration file") + ".")];
    }

    const content = [];
    const files = isObject(data.files) ? Object.values(data.files) : [];
    if (files.some((file) => isObject(file) && file.status === "interrupted")) {
        content.push(note("GitHub stopped answering before all the history was fetched. Reload to fetch the rest."));
    } else if (data.complete !== true) {
        content.push(note("Some files have more commits than were fetched, so older activity may be missing."));
    }
    // A file added after the analysis has no type yet: it goes under "Other".
    for (const f of byFile) f.type = maintenanceTypes.get(f.path) || "Other";
    // Every type's chart starts at the repository's first commit, so they can be compared.
    const from = Math.min(...commits.map((c) => c.date.getTime()));

    const view = document.createElement("div");
    view.className = "maintenance-view";
    const showType = (type) => view.replaceChildren(...maintenanceView(commits, byFile, type, from));

    const commitsPanel = document.createElement("div");
    const types = groupByType(byFile).map(([type, files]) => [type, files.length]);
    if (types.length > 1) commitsPanel.appendChild(typeFilter(types, byFile.length, showType));
    commitsPanel.appendChild(view);
    showType(null);

    const mirrorsPanel = document.createElement("div");
    mirrorsPanel.appendChild(mirrorSection(data.mirrors));
    const history = permissionHistoryPanel(repo);

    content.push(tabs("maintenance", [
        { label: "Commits", panel: commitsPanel },
        { label: "Context file co-evolution", panel: mirrorsPanel },
        { label: "Code co-evolution", panel: codeEvolutionBox(repo) },
        { label: "References", panel: referencesBox(repo) },
        { label: "Permission history", panel: history.panel },
    ], maintenanceTab, (i) => {
        maintenanceTab = i;
        loadTab(i, history);
    }));
    loadTab(maintenanceTab, history);   // the tab chosen last time
    return content;
}

// Fetch the more expensive analyses only when selected.
function loadTab(i, history) {
    if (i === 2) loadCodeEvolution();
    if (i === 3) loadReferences();
    if (i === 4) history.load();
}

// ---- Permission history -------------------------------------------------------
// Pin the earlier commit after the first response, including when the server selected it.
async function fetchHistory(query, base, signal, update) {
    let directories = base ? 0 : -1;
    while (!signal.aborted) {
        const url = "/api/permission-history?" + query + (base ? "&base=" + encodeURIComponent(base) : "");
        const data = await getJson(url, signal);
        if (signal.aborted) return;
        if (data.waiting_for_head || !data.base) return data;
        if (base && base !== data.base.sha) throw new Error("The earlier commit changed during the scan.");
        if (data.directories === undefined) return data;
        if (!Number.isInteger(data.directories) || data.directories <= directories) {
            throw new Error("The scan of the earlier commit stopped making progress.");
        }
        base = data.base.sha;
        directories = data.directories;
        update(data);
    }
}

// Compare an earlier revision with the commit pinned by /api/analyze.
function permissionHistoryPanel(repo) {
    const panel = element("div", "", "permission-history");
    const controls = element("div", "", "history-controls");
    const result = document.createElement("div");
    result.setAttribute("aria-live", "polite");
    const select = document.createElement("select");
    const query = repoQuery(repo);
    let started = false;
    panel.append(scopeNote(["Settings", "Subagent", "Skill", "Command", "Hook", "MCP"],
        "Compares permission rules and tool availability at two commits. Modes, hook behavior and server declarations are excluded."),
        controls, result);

    function showRevisions(data) {
        if (select.options.length) return;
        for (const revision of data.revisions) {
            const option = element("option", dateText(revision.date) + " · " + revision.sha.slice(0, 7));
            option.value = revision.sha;
            select.appendChild(option);
        }
        select.value = data.base.sha;
        const label = element("label", "Compare from ");
        label.appendChild(select);
        controls.append(label, "to ", historyCommit(repo, data.head, true));
    }

    async function compare() {
        historyScan?.abort();
        const scan = new AbortController();
        historyScan = scan;
        const stop = element("button", "Stop", "text-button");
        stop.type = "button";
        stop.addEventListener("click", () => scan.abort());
        result.replaceChildren(waiting("Loading the earlier commit for comparison…", true), stop);
        try {
            const data = await fetchHistory(query, select.value, scan.signal, (batch) => {
                showRevisions(batch);
                const count = batch.directories ? " " + batch.directories.toLocaleString() + " directory listings checked." : "";
                result.replaceChildren(waiting("Scanning earlier commit " + batch.base.sha.slice(0, 7) + "…" + count, true), stop);
            });
            if (historyScan !== scan || !panel.isConnected) return;
            if (scan.signal.aborted) {
                result.replaceChildren(note("Scan of the earlier commit stopped."));
            } else if (data.waiting_for_head) {
                result.replaceChildren(note("Waiting for the file list at the analyzed commit " +
                    data.head.sha.slice(0, 7) + ". The comparison will start when the scan finishes."));
                return;
            } else if (!data.base) {
                result.replaceChildren(note("No earlier commit was found for the current permission files."));
                return;
            } else {
                showRevisions(data);
                result.replaceChildren(...historyResult(repo, data));
                if (!data.error) return;
            }
        } catch (err) {
            if (historyScan !== scan || !panel.isConnected) return;
            result.replaceChildren(scan.signal.aborted ? note("Scan of the earlier commit stopped.") :
                element("p", err.message, "analytics-note error"));
        } finally {
            if (historyScan === scan) historyScan = null;
        }
        const retry = element("button", scan.signal.aborted ? "Resume" : "Try again", "text-button");
        retry.type = "button";
        retry.addEventListener("click", compare);
        result.appendChild(retry);
    }
    select.addEventListener("change", compare);
    return { panel, load() {
        if (started) return;
        started = true;
        compare();
    } };
}

function historyCommit(repo, commit, withDate) {
    const label = (withDate ? dateText(commit.date) + " · " : "") + commit.sha.slice(0, 7);
    return safeLink("https://github.com/" + repo + "/commit/" + commit.sha, label, "intro-date");
}

function historyVerdict(changes) {
    const broader = changes.some((c) => c.direction === "broader");
    const narrower = changes.some((c) => c.direction === "narrower");
    if (broader && narrower) return "Mixed changes to declared access";
    if (broader) return "Broader declared access";
    if (narrower) return "Narrower declared access";
    return changes.length ? "Permission declarations changed" : "No change in comparable permissions";
}

// Show both directions ahead of changes in coverage, including after filtering.
function historyGroups(rows) {
    const groups = [];
    for (const [direction, label] of [
        ["broader", "More permissive"],
        ["narrower", "Less permissive"],
        ["added", "Newly covered by a rule"],
        ["removed", "No longer covered by a rule"],
        ["changed", "Other changes"],
    ]) {
        const changes = rows.filter((c) => c.direction === direction);
        if (changes.length) groups.push({ label, changes });
    }
    return groups;
}

function historyResult(repo, data) {
    const context = note("Earlier commits come from the history of current permission files. The first option is the oldest available. ");
    context.append(historyCommit(repo, data.base, false), " → ", historyCommit(repo, data.head, false));
    if (data.error) {
        const issues = [context, element("p", data.error, "analytics-note error")];
        for (const [label, paths] of [["Earlier", data.before_issues], ["Analyzed", data.after_issues]]) {
            if (paths?.length) issues.push(note(label + " commit · " + paths.join(", ")));
        }
        return issues;
    }
    const changes = data.changes;
    const view = document.createElement("div");
    const agents = AGENT_ORDER.filter((a) => changes.some((c) => c.agent === a));
    const filter = document.createElement("select");
    filter.setAttribute("aria-label", "Filter permission changes by agent");
    filter.appendChild(element("option", "All agents"));
    for (const agent of agents) filter.appendChild(element("option", agent));
    const heading = element("div", "", "history-controls");
    const title = document.createElement("strong");
    heading.appendChild(title);
    if (agents.length > 1) heading.appendChild(filter);
    function show() {
        const rows = filter.selectedIndex > 0 ? changes.filter((c) => c.agent === filter.value) : changes;
        title.textContent = historyVerdict(rows);
        view.replaceChildren();
        if (!rows.length) return;
        for (const { label, changes: group } of historyGroups(rows)) {
            const section = element("section", "", "mirror-group");
            section.append(element("h4", label + " (" + group.length + ")", "permission-heading"),
                           limitedList(group, (c) => historyRow(repo, data, c)));
            view.appendChild(section);
        }
        view.appendChild(note("Only comparable decisions at both commits count toward the direction of change. " +
            "When no rule applies, access depends on agent defaults and user settings. Counts are per agent and scope."));
    }
    filter.addEventListener("change", show);
    show();
    return [heading, view, context];
}

function historyDecision(record) {
    if (!record) return "No rule";
    if (record.decision === "listed") return "Only " + record.pattern;
    const trust = record.status === "needs_trust" ? " after trust" : "";
    if (record.effect === "availability" && record.pattern === "*") {
        return (record.decision === "deny" ? "No tools" : record.implicit ? "Inherited tools" : "All tools") + trust;
    }
    return capitalize(ruleMeaning(record)) + trust;
}

function historyRow(repo, data, change) {
    const item = document.createElement("li");
    const details = element("details", "", "history-change");
    const head = document.createElement("summary");
    head.append(agentList([change.agent]), " ");
    if (change.subject !== "*") head.append(element("code", change.subject, "permission-pattern"), " ");
    else if (change.target !== "tool") head.append("all ");
    head.append([change.target === "tool" && change.subject === "*" ? "tools" : change.target, change.action].filter(Boolean).join(" "));
    if (change.source) head.append(" · " + change.scope + " " + shortFileName(change.source));
    head.append(" · ", element("strong", historyDecision(change.before) + " → " + historyDecision(change.after)));
    details.appendChild(head);
    if (change.reason) details.appendChild(note(change.reason + "."));
    for (const [label, record, commit] of [["Before", change.before, data.base], ["After", change.after, data.head]]) {
        const line = element("div", "", "permission-line reference-head");
        line.append(element("span", label, "permission-action"), historyCommit(repo, commit, false));
        if (record) {
            const path = record.source;
            const link = "https://github.com/" + repo + "/blob/" + commit.sha + "/" + path.split("/").map(encodeURIComponent).join("/");
            line.append(element("code", record.implicit ? historyDecision(record) : record.pattern, "permission-pattern"),
                        pathLink({ path, link }));
        } else line.append("No matching rule");
        details.appendChild(line);
    }
    item.appendChild(details);
    return item;
}

// ---- Code co-evolution ------------------------------------------------------------
// GET /api/codeevolution?repo=owner/repo&sha=<commit> (handleCodeEvolution in agentlens_server/handlers/code_evolution_handler.cpp):
//   { "complete": bool,
//     "files": [{ path, link, folder, globs, last_config_change, code_commits,
//                 source_files (null if unknown), first_code_change, last_code_change, complete,
//                 cut_off (more commits than are fetched: only the newest were counted) }],
//     "no_source": [path, ...],
//     "not_compared": [{ path, type, link }] }
// One entry per config file, shown grouped by folder and globs. folder is the folder it applies to,
// subfolders included ("" is the whole repository). globs: a rule's frontmatter globs, from the
// repository root, which narrow it to the files they match ([] for the whole folder). code_commits counts the commits after the file last changed that
// changed source files there: docs, lockfiles, config files and bot commits don't count.
// no_source: config files applying to no source file (a folder with none, or globs matching none), left out.
// not_compared: config files of the types not compared with the code (only context files and
// rules are), shown in a list that opens.
// Fetched the first time the tab shows, each time the card opens (the server caches it).

// Unfinished work includes progress { sha, remaining, more, rest_remaining?, message?, retry_at? }.
// A final result can still have complete=false when a history was cut off.
const codeEvolution = { box: null, repo: "", loaded: false, scan: null };

function codeEvolutionBox(repo) {
    codeEvolution.scan?.abort();
    const box = document.createElement("div");
    box.className = "code-evolution";
    Object.assign(codeEvolution, { box, repo, loaded: false, scan: null });
    return box;
}

// Only continue when the server has saved progress and there are fewer commits left.
async function fetchCodeEvolution(query, sha, signal, update) {
    const url = "/api/codeevolution?" + query;
    let previous = Infinity;
    while (!signal.aborted) {
        const data = await getJson(url, signal);
        if (signal.aborted) return;
        const progress = data.progress;
        if (progress && (!sha || progress.sha !== sha)) {
            throw new Error("The server returned a different commit.");
        }
        if (!progress || progress.more !== true || progress.message || progress.retry_at) return data;
        if (!Number.isSafeInteger(progress.remaining) || progress.remaining <= 0 || progress.remaining >= previous) {
            throw new Error("The commit scan stopped making progress.");
        }
        previous = progress.remaining;
        update(data);
    }
}

function evolutionProgress(progress) {
    const parts = [];
    if (progress.remaining > 0) parts.push(plural(progress.remaining, "commit") + " left to check.");
    if (Number.isSafeInteger(progress.rest_remaining)) {
        parts.push(NUMBER.format(progress.rest_remaining) + " GitHub REST requests remaining.");
    }
    return parts.join(" ");
}

async function loadCodeEvolution() {
    const { box, repo } = codeEvolution;
    if (!box || !repo || codeEvolution.loaded) return;
    if (analyzed.partial) {
        box.replaceChildren(note("Code co-evolution will start when the repository scan finishes."));
        return;
    }
    codeEvolution.loaded = true;
    const scan = new AbortController();
    codeEvolution.scan = scan;
    const notice = element("div", "", "notice");
    const status = element("span", "Checking code changes in " + repo + "…");
    status.setAttribute("role", "status");
    const elapsed = element("span", "");
    elapsed.setAttribute("aria-hidden", "true");
    const started = Date.now();
    const timer = setInterval(() => {
        elapsed.textContent = " " + Math.floor((Date.now() - started) / 1000) + "s";
    }, 1000);
    const stop = element("button", "Stop", "text-button");
    stop.type = "button";
    stop.addEventListener("click", () => scan.abort());
    const row = element("div", "", "waiting small");
    const controls = element("p", "", "waiting-text");
    controls.append(status, elapsed, " · ", stop);
    row.append(waitingAgent(), controls);
    notice.appendChild(row);
    if (box.firstChild?.classList.contains("notice")) box.firstChild.remove();
    box.prepend(notice);

    function render(data) {
        const content = codeEvolutionContent(Array.isArray(data.files) ? data.files : [],
                                             Array.isArray(data.no_source) ? data.no_source : [],
                                             Array.isArray(data.not_compared) ? data.not_compared : []);
        while (notice.nextSibling) notice.nextSibling.remove();
        box.append(...content);
    }

    let message = "";
    let retryAt = 0;
    try {
        const data = await fetchCodeEvolution(repoQuery(repo), analyzed.sha, scan.signal, (partial) => {
            render(partial);
            status.textContent = "Checking commits in the background. " + evolutionProgress(partial.progress);
        });
        if (data && !scan.signal.aborted) {
            render(data);
            if (!data.progress) {
                notice.remove();
                return;
            }
            message = (data.progress.message || "Analysis paused.") + " " + evolutionProgress(data.progress);
            retryAt = data.progress.retry_at || 0;
        }
    } catch (err) {
        message = err.message;
    } finally {
        clearInterval(timer);
    }
    if (codeEvolution.scan !== scan || !box.isConnected) return;
    status.textContent = scan.signal.aborted ? "Commit scan stopped." : message;
    const resume = element("button", "Resume", "text-button");
    resume.type = "button";
    resume.addEventListener("click", () => {
        codeEvolution.loaded = false;
        loadCodeEvolution();
    });
    const wait = retryAt * 1000 - Date.now();
    if (wait > 0) {
        status.textContent += " Resume after " + new Date(retryAt * 1000).toLocaleTimeString() + ".";
        resume.disabled = true;
        const cooldown = setTimeout(() => { resume.disabled = false; }, wait + 1000);
        scan.signal.addEventListener("abort", () => clearTimeout(cooldown), { once: true });
    }
    notice.replaceChildren(status, " ", resume);
}

// An explanation, then one block per scope that config files apply to (a folder, or a rule's
// globs): the scopes whose code moved most since their files were last edited come first,
// the ones with no code change since in a list that opens. The files of other types close the list.
function codeEvolutionContent(files, noSource, notCompared) {
    const known = files.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.folder === "string" &&
                                      isCount(f.code_commits));
    const leftOut = noSource.filter((path) => typeof path === "string");
    const otherTypes = notCompared.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.type === "string");
    const scope = scopeNote(["Context", "Rule"],
        "Agents load these at session start. Commands, subagents, skills, hooks and settings " +
        "do not have a clear scope, so they are left out of this analysis.");
    if (known.length === 0) {
        const content = [scope, note(leftOut.length > 0
            ? "No context file or rule applies to source files, so there is no code to compare with."
            : "No context file or rule has commits to compare with.")];
        if (otherTypes.length > 0) content.push(notComparedList(otherTypes));
        return content;
    }

    // scope (folder and globs) -> its files, each scope summed up by its most recently edited file.
    const byScope = new Map();
    for (const file of known) {
        const globs = Array.isArray(file.globs) ? file.globs.filter((g) => typeof g === "string") : [];
        const key = file.folder + "\n" + globs.join("\n");
        if (!byScope.has(key)) byScope.set(key, { folder: file.folder, globs, files: [] });
        byScope.get(key).files.push(file);
    }
    const groups = [...byScope.values()].map((g) => ({ ...g, newest: newestEdit(g.files) }));
    groups.sort((a, b) => b.newest.code_commits - a.newest.code_commits || a.folder.localeCompare(b.folder) ||
                          a.globs.length - b.globs.length || a.globs.join().localeCompare(b.globs.join()));

    // No code change since the last edit (and every commit checked): nothing to look at, so
    // in a list that opens. Incomplete ones stay in view: they may have changes not counted yet.
    const moved = groups.filter((g) => g.newest.code_commits > 0 || g.newest.complete === false);
    const still = groups.filter((g) => !moved.includes(g));

    const content = [scope,
                     note("Code changes made in each folder after its configuration files were last edited. " +
                          "A rule with globs only counts the files they match. " +
                          "Only source files count, bot commits are left out.")];
    if (moved.length === 0) content.push(note("No source file changed since the configuration files were last edited."));
    for (const group of moved) content.push(codeFolderBlock(group));
    if (still.length > 0) {
        const closed = document.createElement("details");
        closed.className = "chart-data";
        closed.appendChild(element("summary", plural(still.length, moved.length > 0 ? "other scope" : "scope") +
                                              " with no code change since the last edit"));
        for (const group of still) closed.appendChild(codeFolderBlock(group));
        content.push(closed);
    }
    if (otherTypes.length > 0) content.push(notComparedList(otherTypes));
    return content;
}

// A closed list of the configuration files not compared with the code, one line each:
// the path, then its type ("Skill") after the type's color dot.
function notComparedList(files) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const item = document.createElement("li");
        item.className = "reference-row reference-head";
        const type = element("span", "", "mirror-detail");
        type.append(typeSwatch(file.type), file.type);
        item.append(pathLink(file), type);
        list.appendChild(item);
    }
    const group = document.createElement("details");
    group.className = "chart-data";
    group.append(element("summary", plural(files.length, "other configuration file") + " not compared"), list);
    return group;
}

// The file edited last: the folder's configuration as it stands.
function newestEdit(files) {
    return files.reduce((newest, f) => f.last_config_change > newest.last_config_change ? f : newest);
}

// "4 code commits", "4+ code commits" when not every commit could be checked, or
// "No code change".
function codeCount(file) {
    if (file.code_commits === 0 && file.complete !== false) return "No code change";
    return file.complete === false ? file.code_commits + "+ code commits" : plural(file.code_commits, "code commit");
}

function codeFolderBlock(group) {
    const { folder, globs, files, newest } = group;
    // Same frame as the mirrored files' blocks.
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head";
    const title = document.createElement("span");
    title.className = "code-scope";
    // "Files that apply to packages/web/", "to the whole repository", or to a rule's globs:
    // "Files that apply to src/api/**, test/api/**".
    title.append("Files that apply to ");
    if (globs.length > 0) {
        globs.forEach((glob, i) => {
            if (i > 0) title.append(", ");
            title.append(element("code", glob, "mirror-folder"));
        });
    } else {
        title.append(folder ? element("span", folder + "/", "mirror-folder") : "the whole repository");
    }
    // A fact, not a verdict: no icon. The commit dates can't tell whether the files still
    // match the code.
    const badge = document.createElement("span");
    badge.className = "status-badge";
    const where = globs.length > 0 ? "matching " + globs.join(", ") : "in " + (folder ? folder + "/" : "the repository");
    badge.title = "Commits that changed source files " + where +
                  " after the most recent edit to one of these files.";
    badge.append(codeCount(newest) + " since the last edit");
    head.append(title, badge);
    block.appendChild(head);

    const details = document.createElement("ul");
    details.className = "code-details";
    details.appendChild(element("li", files.length === 1
        ? "Last edited " + dateText(newest.last_config_change)
        : "Last edit to one of them " + dateText(newest.last_config_change) + " (" + fromFolder(folder, newest.path) + ")"));
    if (newest.code_commits > 0) {
        // source_files is null when some commits were counted without fetching their files.
        // Cut off: the oldest commit counted isn't the first one since the edit, only as far
        // back as the fetch went.
        const changed = isCount(newest.source_files) ? plural(newest.source_files, "source file") : "source files";
        const since = newest.cut_off === true ? "From " + dateText(newest.first_code_change) + " on, " : "Since then, ";
        const first = newest.cut_off === true ? "" : " · first " + dateText(newest.first_code_change);
        details.appendChild(element("li", since + plural(newest.code_commits, "commit") + " changed " + changed +
                                          first + " · latest " + dateText(newest.last_code_change)));
    }
    block.appendChild(details);

    if (newest.cut_off === true) {
        block.appendChild(note("Too many changes since the edit: " +
                               "only the most recent were counted."));
    } else if (newest.complete === false) {
        block.appendChild(note("Some commits are still unchecked, so there may be more code changes."));
    }

    block.appendChild(codeFileList(files));
    return block;
}

// The folder's files, each with its own last edit and the code changes since: one line for a
// single file, a list that opens for more.
function codeFileList(files) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const item = document.createElement("li");
        item.className = "reference-row reference-head";
        item.append(pathLink(file), element("span", "last edited " + dateText(file.last_config_change) + " · " +
                                                    codeCount(file).toLowerCase() + " since", "mirror-detail"));
        list.appendChild(item);
    }
    if (files.length === 1) return list;

    const group = document.createElement("details");
    group.className = "chart-data reference-all";
    group.append(element("summary", plural(files.length, "file")), list);
    return group;
}

// ---- References ------------------------------------------------------------------
// GET /api/references?repo=owner/repo&sha=<commit> (handleReferences in agentlens_server/handlers/references_handler.cpp):
//   { "complete": bool, "tree_complete": bool,
//     "files": [{ path, link, last_change, complete,
//                 counts: { found, moved, missing, no_match, unknown },
//                 references: [{ text, kind, line, status, found, looked_for, moved_to,
//                                broken: { path, sha, date, renamed_to } or null, history_checked }] }] }
// kind: path, import ("@file"), link, glob (frontmatter: the files a rule applies to), pattern
// (a glob in the text). status: found; moved (gone, but a file with that name is elsewhere);
// missing; no_match (a glob matching nothing); unknown (outside the repository, ignored by
// git, or never in it). broken: the commit that last changed the path, the one that deleted
// or renamed it. Fetched the first time the tab shows, each time the card opens (the server
// caches it).

const references = { box: null, repo: "", loaded: false, request: 0 };

const BROKEN_STATUSES = ["missing", "moved", "no_match"];

const REFERENCE_KIND = { path: "Path", import: "Import", link: "Link", glob: "Rule glob", pattern: "Pattern" };

function referencesBox(repo) {
    const box = document.createElement("div");
    box.className = "references";
    Object.assign(references, { box, repo, loaded: false });
    references.request++;   // a reply for an earlier box is ignored
    return box;
}

async function loadReferences() {
    const { box, repo } = references;
    if (!box || !repo || references.loaded) return;
    references.loaded = true;
    const request = references.request;
    box.replaceChildren(waiting("Reading the configuration files of " + repo + "… The first time can take a while.", true));

    let content;
    try {
        content = referencesContent(await getJson("/api/references?" + repoQuery(repo)));
    } catch (err) {
        references.loaded = false;   // try again next time the tab shows
        content = [element("p", err.message, "analytics-note error")];
    }
    if (request === references.request) box.replaceChildren(...content);
}

function referencesOf(file) {
    return Array.isArray(file.references) ? file.references.filter((r) => isObject(r) && typeof r.text === "string") : [];
}

function brokenCount(file) {
    return referencesOf(file).filter((r) => BROKEN_STATUSES.includes(r.status)).length;
}

// An explanation, then one block per file with broken references (most first), then the
// other files in one list that opens.
function referencesContent(data) {
    const files = Array.isArray(data.files) ? data.files.filter((f) => isObject(f) && typeof f.path === "string") : [];
    if (files.length === 0) return [note("No Markdown configuration file to read.")];

    const content = [scopeNote("Markdown files of every type",
                               "Settings, hooks, MCP and other files not written in Markdown aren't read."),
                     note("Paths, links, imports and globs written in the configuration files, checked against " +
                          "the repository's files. Code blocks and example paths are skipped.")];
    if (data.tree_complete === false) {
        content.push(note("GitHub cut the list of files short, so only the references that were found are sure."));
    } else if (data.complete === false) {
        content.push(note("Not everything could be checked. Reload to try again."));
    }

    // Missing files first: the serious case. Then the most broken references.
    const missing = (file) => referencesOf(file).filter((r) => r.status === "missing").length;
    const broken = files.filter((f) => brokenCount(f) > 0)
                        .sort((a, b) => missing(b) - missing(a) || brokenCount(b) - brokenCount(a) ||
                                        a.path.localeCompare(b.path));
    const others = files.filter((f) => brokenCount(f) === 0);
    if (broken.length === 0) content.push(note("No broken reference: every path that could be checked is there."));
    for (const file of broken) content.push(referenceFileBlock(file));
    if (others.length > 0) content.push(otherReferenceFiles(others, broken.length > 0));
    return content;
}

function referenceFileBlock(file) {
    // Same frame as the mirrored files' blocks.
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head reference-head";
    head.append(pathLink(file), referenceBadge(file));
    block.appendChild(head);

    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const ref of referencesOf(file).filter((r) => BROKEN_STATUSES.includes(r.status))) {
        list.appendChild(referenceItem(ref, file));
    }
    block.appendChild(list);
    block.append(...referenceGroups(file));
    return block;
}

// Icon and words, never color alone: "2 missing · 1 moved · 1 matching no file".
// The icon is for the worst kind: missing files are the serious case.
function referenceBadge(file) {
    const refs = referencesOf(file);
    const count = (status) => refs.filter((r) => r.status === status).length;
    const missing = count("missing");
    const moved = count("moved");
    const noMatch = count("no_match");

    const parts = [];
    const hints = [];
    if (missing > 0) {
        parts.push(missing + " missing");
        hints.push("Missing: the path is not in the repository anymore.");
    }
    if (moved > 0) {
        parts.push(moved + " moved");
        hints.push("Moved: the path is not there, but a file with the same name is elsewhere.");
    }
    if (noMatch > 0) {
        parts.push(noMatch + " matching no file");
        hints.push("Matching no file: a pattern that no file in the repository matches.");
    }

    const badge = document.createElement("span");
    badge.className = "status-badge";
    badge.title = hints.join("\n");
    badge.append(statusIcon(missing > 0 ? "serious" : "warning"), parts.join(" · "));
    return badge;
}

// "line 12  src/old/api.ts  Path · not in the repository", then when it broke.
function referenceItem(ref, file) {
    const item = document.createElement("li");
    const head = document.createElement("div");
    head.className = "reference-row";
    head.append(element("span", "line " + ref.line, "reference-line"),
                element("code", ref.text, "reference-text"),
                element("span", (REFERENCE_KIND[ref.kind] || "Path") + " · " + referenceProblem(ref), "mirror-detail"));
    item.appendChild(head);
    if (ref.status === "missing" || ref.status === "moved") item.appendChild(breakageLine(ref, file));
    return item;
}

function referenceProblem(ref) {
    if (ref.status === "missing") return "not in the repository";
    if (ref.status === "moved") {
        const places = Array.isArray(ref.moved_to) ? ref.moved_to : [];
        return "not there; the same name is at " + places.join(", ");
    }
    return ref.kind === "glob" ? "matches no file, so the rule never applies" : "matches no file";
}

// "Deleted in abc1234 on Mar 2, 2025 · the file was edited after that, on Dec 17, 2026".
// Edited after is the telling part: someone worked on the file and left the path in.
function breakageLine(ref, file) {
    const line = document.createElement("div");
    line.className = "reference-broken";
    const broken = isObject(ref.broken) ? ref.broken : null;
    if (!broken) {
        // Only when GitHub stopped answering, or there were more paths than one request looks
        // up: the server keeps what it found, and the next request carries on.
        line.append("Its history couldn't be searched yet, so it may also never have been in this branch. " +
                    "Reload to finish the check.");
        return line;
    }

    const shown = broken.path !== ref.text ? " (" + broken.path + ")" : "";
    line.append((broken.renamed_to ? "Renamed to " + broken.renamed_to : "Deleted") + shown + " in ",
                referenceCommit(broken.sha), " on " + dateText(broken.date));
    const brokeAt = new Date(broken.date);
    const editedAt = new Date(file.last_change);
    if (!isNaN(brokeAt) && !isNaN(editedAt)) {
        line.append(" · ");
        line.appendChild(editedAt > brokeAt
            ? element("strong", "the file was edited after, on " + dateText(file.last_change))
            : document.createTextNode("the file wasn't edited since"));
    }
    return line;
}

function referenceCommit(sha) {
    const url = "https://github.com/" + references.repo + "/commit/" + encodeURIComponent(sha || "");
    const link = safeLink(sha ? url : "", sha ? sha.slice(0, 7) : "a commit", "intro-date");
    if (sha) link.title = "Commit " + sha;
    return link;
}

// The references that aren't broken, in two closed groups: the ones found, then the ones
// that can't be checked (kept apart: they say nothing about this repository).
function referenceGroups(file) {
    const refs = referencesOf(file);
    if (refs.length === 0) return [note("No references to files.")];

    const groups = [];
    const found = refs.filter((r) => r.status === "found");
    if (found.length > 0) {
        groups.push(referenceGroup(found.length + " found", found,
            (r) => r.found && r.found !== r.text ? "found at " + r.found : "found"));
    }
    const unknown = refs.filter((r) => r.status === "unknown");
    if (unknown.length > 0) {
        const group = referenceGroup(plural(unknown.length, "reference") + " that can't be checked", unknown,
                                     () => "not found");
        group.insertBefore(note("Not found in the repository, but that doesn't mean they're broken: they may " +
                                "point outside it (another project, a package, a page of a website), to files " +
                                "git ignores, or to files the build makes."), group.children[1]);
        groups.push(group);
    }
    return groups;
}

// A closed list: "line 12  src/api.ts  Path · found".
function referenceGroup(title, refs, describe) {
    const details = document.createElement("details");
    details.className = "chart-data reference-all";
    details.appendChild(element("summary", title));
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const ref of refs) {
        const item = document.createElement("li");
        item.className = "reference-row";
        item.append(element("span", "line " + ref.line, "reference-line"),
                    element("code", ref.text, "reference-text"),
                    element("span", (REFERENCE_KIND[ref.kind] || "Path") + " · " + describe(ref), "mirror-detail"));
        list.appendChild(item);
    }
    details.appendChild(list);
    return details;
}

// The files with nothing broken, one line each, in a list that opens.
function otherReferenceFiles(files, afterBroken) {
    const details = document.createElement("details");
    details.className = "chart-data";
    const label = plural(files.length, (afterBroken ? "other " : "") + "file") + " with no broken reference";
    details.appendChild(element("summary", label));
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const block = document.createElement("div");
        block.className = "mirror-group";
        const head = document.createElement("div");
        head.className = "mirror-head reference-head";
        head.appendChild(pathLink(file));
        block.append(head, ...referenceGroups(file));
        details.appendChild(block);
    }
    return details;
}

// ---- Mirrored instructions (Context Files only) ------------------------------------------------------
// Reads data.mirrors from /api/getcommits, as written by agentlens_server/analytics/drift.cpp:
//   [{ folder, status, behind, complete, files: [{ path, role, behind, last_change, target }] }]
// target: only for symlinks, where it points from the repo root ("" if unknown).
// status: identical, updated_together, drifting, stale, linked. role: copy, symlink, pointer.
// The hint is the badge's hover text: what the status does (and doesn't) promise.

const MIRROR_STATUS = {
    identical:        { label: "Identical",        icon: "identical",
                        hint: "The copies have the same content, byte for byte." },
    updated_together: { label: "Updated together", icon: "good",
                        hint: "No copy missed a change to the others. Their content may still differ." },
    drifting:         { label: "Drifting",         icon: "warning",
                        hint: "A copy missed one or two changes to the others." },
    stale:            { label: "Stale",            icon: "serious",
                        hint: "A copy missed three or more changes to the others." },
    linked:           { label: "Linked",           icon: "linked",
                        hint: "Only one real copy: the others are symlinks or small pointers to it." },
};

// One block per folder with mirrored files: the folder, its status (icon and words,
// never color alone), and each file with how far behind it is. Null when there are none.
// The tab names it, so no title: an explanation, then one block per folder. A note
// instead when no folder has two context files.
function mirrorSection(groups) {
    const section = document.createElement("section");
    section.className = "mirrors";
    section.setAttribute("aria-label", "Context file co-evolution");
    section.appendChild(scopeNote(["Context"], "Each agent reads its own context file, so a folder may have several saying the same."));
    if (!Array.isArray(groups) || groups.length === 0) {
        section.appendChild(note("No folder has context files for more than one agent, so there is nothing to compare."));
        return section;
    }
    section.appendChild(note("Context files in the same folder targeting different agents. " +
                             "A file is behind when another is updated more recently."));
    for (const group of groups) section.appendChild(mirrorGroup(group));
    return section;
}

function mirrorGroup(group) {
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head";
    head.append(element("span", group.folder ? group.folder + "/" : "Repository root", "mirror-folder"),
                statusBadge(group.status, group.behind));
    block.appendChild(head);

    const list = document.createElement("ul");
    list.className = "mirror-files";
    for (const file of Array.isArray(group.files) ? group.files : []) {
        const item = document.createElement("li");
        // The path from the group's folder (".claude/CLAUDE.md"), linking to the whole file.
        const shown = fromFolder(group.folder, file.path);
        const known = maintenanceFiles.get(file.path);
        item.append(known ? pathLink(Object.assign({}, known, { path: shown })) : element("span", shown, "path"),
                    element("span", mirrorDetail(file, group), "mirror-detail"));
        list.appendChild(item);
    }
    block.appendChild(list);

    if (group.complete === false) {
        block.appendChild(note("Some history was cut off, so a copy may be further behind than shown."));
    }
    return block;
}

// A repo path as seen from a group's folder: "packages/web/AGENTS.md" from "packages/web"
// is "AGENTS.md". Paths outside the folder stay whole.
function fromFolder(folder, path) {
    return folder && path.startsWith(folder + "/") ? path.slice(folder.length + 1) : path;
}

// An identical group's copies have the same content, so none of them is behind.
function mirrorDetail(file, group) {
    if (file.role === "symlink") {
        return file.target ? "symlink to " + fromFolder(group.folder, file.target)
                           : "symlink: always the same as the file it points to";
    }
    if (file.role === "pointer") return "pointer: too small to hold instructions itself";
    const changed = file.last_change ? "last changed " + FULL_DATE.format(new Date(file.last_change)) : "";
    if (group.status === "identical") return ["same content", changed].filter(Boolean).join(" · ");
    if (!isCount(file.behind) || file.behind === 0) return ["up to date", changed].filter(Boolean).join(" · ");
    return [plural(file.behind, "change") + " behind", changed].filter(Boolean).join(" · ");
}

function statusBadge(status, behind) {
    const known = MIRROR_STATUS[status] || { label: String(status), icon: "linked", hint: "" };
    const badge = document.createElement("span");
    badge.className = "status-badge";
    if (known.hint) badge.title = known.hint;
    const text = (status === "drifting" || status === "stale") && isCount(behind)
        ? known.label + " · " + plural(behind, "change") + " behind"
        : known.label;
    badge.append(statusIcon(known.icon), text);
    return badge;
}

// Small status icons: an equals sign or a check in a circle, a warning triangle, an
// exclamation in a circle, a link.
// The shape tells them apart too, so the color is never the only cue.
function statusIcon(kind) {
    const svg = svgElement("svg", { class: "status-icon " + kind, viewBox: "0 0 16 16", "aria-hidden": "true" });
    if (kind === "identical") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M4.8 6.4h6.4M4.8 9.6h6.4", class: "status-mark" }));
    } else if (kind === "good") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M4.8 8.2l2.1 2.1 4.3-4.6", class: "status-mark" }));
    } else if (kind === "warning") {
        svg.append(svgElement("path", { d: "M8 1.5l7 12.5H1z", class: "status-fill" }),
                   svgElement("path", { d: "M8 6v3.6M8 11.6v.1", class: "status-mark" }));
    } else if (kind === "serious") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M8 4.4v4.4M8 11.3v.1", class: "status-mark" }));
    } else {
        svg.append(svgElement("path", { d: "M6.6 9.4l2.8-2.8M7.4 4.6l1.1-1.1a2.6 2.6 0 013.7 3.7l-1.1 1.1M8.6 11.4l-1.1 1.1a2.6 2.6 0 01-3.7-3.7l1.1-1.1",
                                        class: "status-line" }));
    }
    return svg;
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

// "Mar 2, 2025" from an ISO 8601 date, "an unknown date" if there is none.
function dateText(iso) {
    const date = new Date(iso);
    return iso && !isNaN(date) ? FULL_DATE.format(date) : "an unknown date";
}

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
// Reads data.analytics, as written by handleAnalyze (agentlens_server/handlers/repo_handlers.cpp)
// with the to_json functions in agentlens_core/analytics/structure.cpp:
//   size              { total_size, min_size, max_size, mean_size, median_size }   (bytes)
//   location          { top_level, nested, max_depth }
//   size_by_type      { "<Type>": <size object>, ... }
//   location_by_type  { "<Type>": <location object>, ... }
// Only the keys above are read, so extra keys in these objects are ignored.
// The distribution charts are drawn from data.files (each file's size and path).

let analyticsOpen = false;   // closed again for each analysis

let analyticsTab = 0;         // 0: Overview, 1: Timeline, 2: Topics, 3: Permissions; back to 0 for each analysis

function setAnalyticsOpen(open) {
    analyticsOpen = open;
    const card = document.getElementById("analytics-card");
    const toggle = document.getElementById("analytics-toggle");
    if (card) card.hidden = !open;
    if (toggle) toggle.setAttribute("aria-expanded", String(open));
    if (open) loadAnalyticsTab(analyticsTab);
}

// The tabs drawn from the server load the first time they show.
function loadAnalyticsTab(i) {
    if (i === 1) loadIntroductions();
    if (i === 2) loadTopics();
    if (i === 3) loadPermissions();
}

// Four tabs: Overview (size, types, location, from the analysis), Timeline (when each
// type was introduced, from the commit history), Topics (what the context files talk
// about, from their headings) and Permissions (what the configuration allows, asks about
// or denies, per agent). The last three are fetched the first time they show.
function buildAnalytics(analytics, files, groups, repo, branch) {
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

    const panels = [
        { label: "Overview", panel: grid },
        { label: "Timeline", panel: introductionsBox(repo, branch) },
        { label: "Topics", panel: topicsBox(repo) },
        { label: "Permissions", panel: permissionsBox(repo) },
    ];
    card.appendChild(tabs("analytics", panels, analyticsTab, (i) => {
        analyticsTab = i;
        loadAnalyticsTab(i);
    }));
    return card;
}

// A row of tabs over their panels; only the selected panel shows. The arrow keys move
// between tabs. onSelect(i) runs when the user picks a tab, not for the first one shown.
function tabs(id, items, selected, onSelect) {
    const wrap = document.createElement("div");
    const list = document.createElement("div");
    list.className = "tabs";
    list.setAttribute("role", "tablist");

    const buttons = items.map((item, i) => {
        const button = document.createElement("button");
        button.type = "button";
        button.className = "tab";
        button.id = id + "-tab-" + i;
        button.textContent = item.label;
        button.setAttribute("role", "tab");
        button.setAttribute("aria-controls", id + "-panel-" + i);
        item.panel.id = id + "-panel-" + i;
        item.panel.setAttribute("role", "tabpanel");
        item.panel.setAttribute("aria-labelledby", button.id);
        button.addEventListener("click", () => select(i, true));
        button.addEventListener("keydown", (event) => {
            const step = event.key === "ArrowRight" ? 1 : event.key === "ArrowLeft" ? -1 : 0;
            if (step === 0) return;
            event.preventDefault();
            select((i + step + items.length) % items.length, true);
            buttons[(i + step + items.length) % items.length].focus();
        });
        list.appendChild(button);
        return button;
    });

    function select(chosen, byUser) {
        buttons.forEach((button, i) => {
            button.setAttribute("aria-selected", String(i === chosen));
            button.tabIndex = i === chosen ? 0 : -1;
            items[i].panel.hidden = i !== chosen;
        });
        if (byUser) onSelect(chosen);
    }

    wrap.append(list, ...items.map((item) => item.panel));
    select(selected, false);
    return wrap;
}

// ---- Topics of the context files ----------------------------------------------------
// GET /api/topics?repo=owner/repo&sha=<commit> (handleTopics in agentlens_server/handlers/topics_handler.cpp):
//   { "complete": bool, "files_read": n, "without_headings": n,
//     "counts": { "<topic>": files, ... },
//     "files": [{ path, link, read, title, topics: [topic, ...],
//                 headings: [{ text, level, line, topics: [topic, ...], inherited }] }],
//     "unclassified": [{ heading, count }] }
// Only the Markdown context files (CLAUDE.md, AGENTS.md, ...) are read. A heading's topics
// come from its words (agentlens_server/analytics/topics.cpp); inherited: it had none of its
// own and takes its section's.

const topics = { box: null, repo: "", loaded: false, request: 0 };

const TOPICS_STUDY_URL = "https://dl.acm.org/doi/10.1145/3840295";

// The categories of the study, in its order, with its description (Table 3).
const TOPICS = {
    system_overview:                { label: "System overview",
                                      hint: "A general overview of the system, or its key features." },
    ai_integration:                 { label: "AI integration",
                                      hint: "How the coding agent should behave, and how to use other AI tools." },
    documentation:                  { label: "Documentation",
                                      hint: "Other documents, links or references to read." },
    architecture:                   { label: "Architecture",
                                      hint: "The high-level structure, design principles or key components." },
    implementation_details:         { label: "Implementation details",
                                      hint: "How to write the code, coding style included." },
    build_and_run:                  { label: "Build and run",
                                      hint: "How to compile and run the application, often with its commands." },
    testing:                        { label: "Testing",
                                      hint: "How to run the automated tests." },
    configuration_and_environments: { label: "Configuration and environments",
                                      hint: "Configuring the system, setting up development or production." },
    devops:                         { label: "DevOps",
                                      hint: "Deployment, releases and operations, such as CI/CD pipelines." },
    development_process:            { label: "Development process",
                                      hint: "The development workflow, such as how to use Git." },
    project_management:             { label: "Project management",
                                      hint: "Planning, organizing and managing the project." },
    maintenance:                    { label: "Maintenance",
                                      hint: "Keeping the system maintainable: readability, finding and fixing bugs." },
    debugging:                      { label: "Debugging",
                                      hint: "Error handling, and finding and fixing issues." },
    performance:                    { label: "Performance",
                                      hint: "System performance and optimizations." },
    security:                       { label: "Security",
                                      hint: "Security considerations, vulnerabilities and best practices." },
    ui_ux:                          { label: "UI/UX",
                                      hint: "The user interface and user experience." },
};

// The study's groups of topics, in its order.
const TOPIC_GROUPS = [
    { label: "General",        topics: ["system_overview", "ai_integration", "documentation"] },
    { label: "Implementation", topics: ["architecture", "implementation_details"] },
    { label: "Build",          topics: ["build_and_run", "testing", "configuration_and_environments", "devops"] },
    { label: "Management",     topics: ["development_process", "project_management"] },
    { label: "Quality",        topics: ["maintenance", "debugging", "performance", "security", "ui_ux"] },
];

function topicsBox(repo) {
    const box = document.createElement("div");
    box.className = "topics";
    Object.assign(topics, { box, repo, loaded: false });
    topics.request++;   // a reply for an earlier box is ignored
    return box;
}

async function loadTopics() {
    const { box, repo } = topics;
    if (!box || !repo || topics.loaded) return;
    topics.loaded = true;
    const request = topics.request;
    box.replaceChildren(waiting("Reading the context files of " + repo + "…", true));

    let content;
    try {
        content = topicsContent(await getJson("/api/topics?" + repoQuery(repo)));
    } catch (err) {
        topics.loaded = false;   // try again next time the tab shows
        content = [element("p", err.message, "analytics-note error")];
    }
    if (request === topics.request) box.replaceChildren(...content);
}

// "Testing · Architecture", in the study's order; unknown names are skipped.
function topicLabels(names) {
    return (Array.isArray(names) ? names : []).filter((t) => TOPICS[t]).map((t) => TOPICS[t].label).join(" · ");
}

// An explanation, the share of files per topic, then each file's
// topics and the headings no topic matched, in lists that open.
function topicsContent(data) {
    const files = Array.isArray(data.files) ? data.files.filter((f) => isObject(f) && typeof f.path === "string") : [];
    if (files.length === 0) return [note("No context file written in Markdown (CLAUDE.md, AGENTS.md, ...) to read.")];

    const intro = note("Topics mentioned in Context files, from markdown headings. Uses the 16 categories of ");
    // A fixed address, not one from the server: safeLink only allows GitHub's.
    const study = element("a", "Agent READMEs study");
    study.href = TOPICS_STUDY_URL;
    study.target = "_blank";
    study.rel = "noopener noreferrer";
    intro.append(study, ". ");
    intro.append("A heading matches a topic with a regular expression, so a section may cover more than its title says.");
    const content = [scopeNote(["Context"], "The 16 categories come from a study of context files."), intro];

    const read = isCount(data.files_read) ? data.files_read : files.filter((f) => f.read).length;
    if (data.complete === false) content.push(note("Some files couldn't be read. Reload to try again."));
    if (read > 0) content.push(topicsTable(isObject(data.counts) ? data.counts : {}, files, read));
    if (isCount(data.without_headings) && data.without_headings > 0) {
        content.push(note(plural(data.without_headings, "file") + " without headings count in no topic."));
    }

    content.push(topicFiles(files));
    const unclassified = Array.isArray(data.unclassified)
        ? data.unclassified.filter((u) => isObject(u) && typeof u.heading === "string" && isCount(u.count)) : [];
    if (unclassified.length > 0) content.push(unclassifiedHeadings(unclassified));
    return content;
}

// The groups of the study, each with how many files have at least one of its topics, and its
// topics underneath, the most common first. General, Implementation and Build on the left,
// Management and Quality on the right; one under the other when there is no room.
function topicsTable(counts, files, read) {
    const count = (name) => (isCount(counts[name]) ? counts[name] : 0);

    const wrap = document.createElement("div");
    wrap.appendChild(element("p", "Share of the " + plural(read, "context file") + " read. A group counts " +
                                  "each file once.", "topics-caption"));
    const grid = document.createElement("div");
    grid.className = "topics-grid";
    for (const column of [TOPIC_GROUPS.slice(0, 3), TOPIC_GROUPS.slice(3)]) {
        const table = statsTable(["Topic", "Files"]);
        table.tBodies[0].remove();   // one body per group instead
        for (const group of column) {
            const body = table.createTBody();
            body.className = "topic-group";

            const inGroup = files.filter((f) => Array.isArray(f.topics) && f.topics.some((t) => group.topics.includes(t)));
            const head = document.createDocumentFragment();
            const name = element("span", group.label);
            name.title = "Files with at least one of: " + group.topics.map((t) => TOPICS[t].label).join(", ");
            head.append(name, meter(inGroup.length / read));
            const headRow = statRow(head, countCell(inGroup.length, read));
            headRow.className = "topic-group-head";
            body.appendChild(headRow);

            const sorted = [...group.topics].sort((a, b) => count(b) - count(a) ||
                                                            group.topics.indexOf(a) - group.topics.indexOf(b));
            for (const topic of sorted) {
                const label = element("span", TOPICS[topic].label);
                label.title = TOPICS[topic].hint;
                const row = statRow(label, countCell(count(topic), read));
                row.className = "topic-row";
                body.appendChild(row);
            }
        }
        grid.appendChild(table);
    }
    wrap.appendChild(grid);
    return wrap;
}

// Each file with its topics; its headings, and which topics they gave, in a list that opens.
function topicFiles(files) {
    const group = document.createElement("details");
    group.className = "chart-data";
    group.appendChild(element("summary", "Topics of each file"));
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const block = document.createElement("div");
        block.className = "mirror-group";
        const head = document.createElement("div");
        head.className = "mirror-head reference-head";
        const found = file.read === false ? "couldn't be read"
                    : topicLabels(file.topics) || (Array.isArray(file.headings) && file.headings.length > 0
                                                   ? "no topic found" : "no headings");
        head.append(pathLink(file), element("span", found, "mirror-detail"));
        block.appendChild(head);

        const headings = Array.isArray(file.headings) ? file.headings.filter((h) => isObject(h) && typeof h.text === "string") : [];
        if (headings.length > 0) block.appendChild(headingList(headings));
        group.appendChild(block);
    }
    return group;
}

// "line 12  ## Testing  Testing", closed.
function headingList(headings) {
    const details = document.createElement("details");
    details.className = "chart-data reference-all";
    details.appendChild(element("summary", plural(headings.length, "heading")));
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const heading of headings) {
        const item = document.createElement("li");
        item.className = "reference-row";
        const labels = topicLabels(heading.topics);
        const found = !labels ? "no topic" : heading.inherited === true ? labels + " (from its section)" : labels;
        item.append(element("span", "line " + heading.line, "reference-line"),
                    element("code", "#".repeat(isCount(heading.level) ? heading.level : 1) + " " + heading.text,
                            "reference-text"),
                    element("span", found, "mirror-detail"));
        list.appendChild(item);
    }
    details.appendChild(list);
    return details;
}

// The headings no topic matched, the most frequent first (as cleaned by the server).
function unclassifiedHeadings(unclassified) {
    const group = document.createElement("details");
    group.className = "chart-data";
    group.appendChild(element("summary", plural(unclassified.length, "heading") + " with no topic"));
    group.appendChild(note("Counted in no topic. Most are names specific to the project; some show words " +
                           "the topic lists miss."));
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const { heading, count } of unclassified) {
        const item = document.createElement("li");
        item.className = "reference-row";
        item.append(element("code", heading, "reference-text"));
        if (count > 1) item.append(element("span", "in " + plural(count, "place"), "mirror-detail"));
        list.appendChild(item);
    }
    group.appendChild(list);
    return group;
}

// ---- Permissions ---------------------------------------------------------------------
// Reads /api/permissions, as written by agentlens_server/handlers/permissions_handler.cpp
// and agentlens_core/analytics/permissions*.cpp (to_json):
//   rules:   [{ source, dialect, applies_to, scope, key, decision, effect, target, pattern,
//               implicit, status, note, action, subjects }]
//   modes:   [{ source, dialect, applies_to, scope, key, value, status, note }]
//   hooks:   [{ source, dialect, applies_to, scope, event, matcher, condition, run, status }]
//   servers: [{ source, dialect, applies_to, scope, name, remote, run, status, note,
//               disabled_for, disabled_by }]
//   agents, conflicts: [{ stricter, covered, agents, sole_for }], conflicts_cut,
//   broad_grants: [{ rule, agents, exceptions }],
//   comparisons: [{ target, subject, action, denied, asked, allowed, none, differs, rules }],
//   file_differences: [{ source, groups: [{ agents, rules }] }]   (rules: indexes in rules)
//   files:   [{ path, link, type, written_for, read, too_large, ok, unread }]
//   files_read, complete
// Findings, what each agent may do, conflicts and what has no effect.
// Fetched the first time the Permissions tab shows, once per analysis.

const permissions = { box: null, repo: "", loaded: false, request: 0 };

// Rows of a list shown before its "Show all" button.
const PERMISSION_ROWS = 10;

const TRUST_TEXT = "after user trusts the repo";

// A decision as a table cell says it.
const DECISION_WORDS = { deny: "denied", ask: "asks first", allow: "allowed" };
const STRICTNESS = { allow: 0, ask: 1, deny: 2 };

function permissionsBox(repo) {
    const box = document.createElement("div");
    box.className = "permissions";
    Object.assign(permissions, { box, repo, loaded: false });
    permissions.request++;   // a reply for an earlier box is ignored
    return box;
}

async function loadPermissions() {
    const { box, repo } = permissions;
    if (!box || !repo || permissions.loaded) return;
    permissions.loaded = true;
    const request = permissions.request;
    box.replaceChildren(waiting("Reading the permission files of " + repo + "…", true));

    let content;
    try {
        content = permissionsContent(await getJson("/api/permissions?" + repoQuery(repo)));
    } catch (err) {
        permissions.loaded = false;   // try again next time the tab shows
        content = [element("p", err.message, "analytics-note error")];
    }
    if (request === permissions.request) box.replaceChildren(...content);
}

// The objects of a list from the server that have a string field, the others skipped.
function recordsWith(list, field) {
    return Array.isArray(list) ? list.filter((r) => isObject(r) && typeof r[field] === "string") : [];
}

function appliesTo(record, agent) {
    return Array.isArray(record.applies_to) && record.applies_to.includes(agent);
}

// The agents of a list from the server, in AGENT_ORDER.
function agentNamesIn(list) {
    return Array.isArray(list) ? AGENT_ORDER.filter((agent) => list.includes(agent)) : [];
}

// The rules at the indexes of a list from the server, unknown indexes skipped.
function rulesAt(indexes, rules) {
    return Array.isArray(indexes) ? indexes.map((i) => rules[i]).filter((r) => r !== undefined) : [];
}

// The scope callout, a caution, findings, the comparison of agents, conflicts, what has no effect,
// then the files read.
function permissionsContent(data) {
    const rules = recordsWith(data.rules, "pattern");
    const modes = recordsWith(data.modes, "key");
    const hooksOff = modes.filter((m) => m.scope === "agent" && m.key === "disableAllHooks" &&
                                         m.value === "true" && m.status !== "no_effect");
    const hooks = recordsWith(data.hooks, "event").map((hook) => {
        const off = hooksOff.filter((m) => agentNamesIn(hook.applies_to).some((a) => appliesTo(m, a)));
        return { ...hook, disabled_for: off.flatMap((m) => m.applies_to),
                 disabled_by: off.map((m) => m.source + " disableAllHooks") };
    });
    const servers = recordsWith(data.servers, "name");
    const files = recordsWith(data.files, "path");
    const content = [
        scopeNote(["Command", "Subagent", "Skill", "Settings", "Hook", "MCP"],
                  "Context files and rules hold instructions, not permissions."),
        note("What the repository declares. User and managed settings, command-line flags and each " +
             "user's trust choice can add to it or override it."),
    ];
    if (files.length === 0) {
        content.push(note("No settings, subagent, skill, command, hook or MCP file to read."));
        return content;
    }
    if (data.complete === false) content.push(note("Some files couldn't be read. Reload to try again."));

    const agents = agentNamesIn(data.agents);
    if (agents.length === 0) {
        content.push(note("None of these files declares a permission, a mode, a hook or an MCP server."));
    } else {
        const byPath = new Map(files.map((f) => [f.path, f]));
        content.push(permissionFindings(agents, rules, modes, hooks, servers, data, byPath),
                     agentComparison(agents, rules, modes, hooks, servers, data.comparisons),
                     ...conflictList(data.conflicts, data.conflicts_cut === true, rules, byPath),
                     ...noEffectList(rules, modes, hooks, servers, byPath));
    }
    content.push(permissionFiles(files));
    return content;
}

// ---- Findings

// A finding opens to the declarations behind it, with a link to each source.
function findingRow({ agent, subject, summary, evidence }, byPath) {
    const item = document.createElement("li");
    const details = document.createElement("details");
    const head = document.createElement("summary");
    head.append(agent ? agentList([agent]) : element("strong", subject + "  ·"), " ", summary);
    details.append(head, limitedList(evidence, ({ record, label, text }) => {
        const line = element("li", "", "permission-line reference-head");
        line.append(element("span", label, "permission-action"));
        const value = text ?? record.pattern;
        if (value) line.append(element("code", value, "permission-pattern"));
        line.append(pathLink(byPath.get(record.source) || { path: record.source }));
        return line;
    }));
    item.appendChild(details);
    return item;
}

// The grant's reach, before narrower rules are applied.
function grantReach(rule) {
    const subjects = subjectsOfRule(rule);
    if (subjects.includes("*")) {
        if (rule.target === "file") return rule.action === "read" ? "reads of any file" :
                                           rule.action === "write" ? "writes to any file" : "access to all files";
        if (rule.action === "search") return "all web searches";
        return { shell: "all shell commands", network: "all network destinations", tool: "all tools",
                 mcp: "all MCP tools", skill: "all skills", agent: "all subagents" }[rule.target] || rule.pattern;
    }
    if (rule.target === "mcp") return "all tools on " + subjects[0].slice(0, -2);
    return subjects.map((s) => s.slice(0, -2)).join(", ") + " with any arguments";
}

function broadFindings(agent, grants, rules, covered) {
    const findings = [];
    for (const grant of grants) {
        const rule = rules[grant.rule];
        if (!rule || !agentNamesIn(grant.agents).includes(agent)) continue;
        const exceptions = rulesAt(grant.exceptions, rules).filter((r) => appliesTo(r, agent) && !covered.has(r));
        const scope = rule.scope === "agent" ? "" : " in " + rule.scope + " " + shortFileName(rule.source);
        const trust = rule.status === "needs_trust" ? " after trust" : "";
        const summary = ["allows " + grantReach(rule) + scope + trust];
        for (const exception of exceptions.slice(0, 2)) {
            summary.push((exception.decision === "deny" ? "denies " : "asks before ") + exception.pattern);
        }
        if (exceptions.length > 2) summary.push("+" + (exceptions.length - 2) + " more");
        const evidence = [rule, ...exceptions].map((r) => ({ record: r, label: ruleMeaning(r) }));
        findings.push({ agent, summary: summary.join(" · "), evidence });
    }
    return findings;
}

// Count declarations once per agent. A trusted project may still have restrictions.
function trustFindings(agent, rules, modes, hooks, servers, covered) {
    const evidence = [];
    const counts = new Map();
    function add(record, label, text) {
        if (record.status !== "needs_trust" || !appliesTo(record, agent) ||
            agentNamesIn(record.disabled_for).includes(agent) || covered.has(record)) return;
        evidence.push({ record, label, text });
        counts.set(label, (counts.get(label) || 0) + 1);
    }
    for (const rule of rules) {
        if (rule.decision !== "allow") add(rule, rule.decision + " rule");
        else if (rule.key === "permissions.additionalDirectories") add(rule, "extra folder");
        else if (rule.key === "sandbox_workspace_write.writable_roots") add(rule, "writable folder");
        else if (rule.effect === "availability") add(rule, "availability rule");
        else if (rule.target === "shell") add(rule, "shell allow rule");
        else add(rule, "allow rule");
    }
    for (const hook of hooks) add(hook, "hook", hook.event + " · " + hook.run);
    for (const server of servers) {
        add(server, server.remote ? "remote MCP server" : "local MCP server", server.name);
    }
    for (const mode of modes) add(mode, "setting", mode.key + " = " + mode.value);
    if (evidence.length === 0) return [];
    const summary = [...counts].map(([word, n]) => plural(n, word)).join(" · ");
    return [{ agent, summary, evidence }];
}

// Group grants by the one rule that fully overrides each of them for this agent.
function soleFindings(agent, conflicts, rules) {
    const groups = new Map();
    for (const conflict of conflicts) {
        const grant = rules[conflict.covered];
        const restriction = rules[conflict.stricter];
        if (!restriction || !grant || grant.decision !== "allow" || grant.effect !== "permission" ||
            !agentNamesIn(conflict.sole_for).includes(agent)) continue;
        if (!groups.has(restriction)) groups.set(restriction, []);
        groups.get(restriction).push(grant);
    }
    return [...groups].map(([restriction, grants]) => {
        const files = new Set(grants.map((r) => r.source));
        const summary = restriction.pattern + " is the only rule that fully overrides " +
                        plural(grants.length, "grant") + " in " + plural(files.size, "file");
        const evidence = [restriction, ...grants].map((r) => ({ record: r, label: ruleMeaning(r) }));
        return { agent, summary, evidence };
    });
}

// A missing tool list grants the parent's available tools. An empty list grants none.
function inheritsTools(rule) {
    return rule.scope === "subagent" && rule.key === "tools" && rule.effect === "availability" &&
           rule.implicit === true && rule.pattern === "*" && rule.decision === "allow";
}

function inheritanceReason(rule, agent) {
    if (agent === "Cursor" && rule.dialect === "Cursor") return "uses parent tools";
    if (agent === "Cursor" && !appliesTo(rule, "Claude")) return "ignores Claude’s tool list";
    if (agent === "Codex") return "inherits session tools and approval policy";
    return "no tool list specified";
}

function inheritedFindings(agent, rules, modes, covered) {
    const tools = rules.filter((r) => r.scope === "subagent" && r.effect === "availability" &&
                                      r.status !== "no_effect" && appliesTo(r, agent));
    const subagents = groupBySource(tools);
    const settings = groupBySource(modes.filter((m) => m.scope === "subagent" && m.status !== "no_effect" &&
                                                       appliesTo(m, agent)));
    const evidence = [];
    let limited = 0;
    for (const [source, list] of subagents) {
        const record = list.find(inheritsTools);
        if (!record || covered.has(record)) continue;
        const removed = list.filter((r) => r.decision === "deny").map((r) => r.pattern);
        if (removed.includes("*")) continue;
        const details = [];
        if (removed.length) {
            ++limited;
            details.push("except " + removed.join(", "));
        }
        for (const mode of settings.get(source) || []) details.push(mode.key + " = " + mode.value);
        if (record.status === "needs_trust") details.push("after trust");
        evidence.push({ record, label: inheritanceReason(record, agent), text: details.join(" · ") });
    }
    if (!evidence.length) return [];
    const count = evidence.length;
    const total = subagents.size === 1 ? "1 subagent" : count + " of " + plural(subagents.size, "subagent");
    const exclusions = count === 1 ? " with exclusions" : " · " + limited + " with exclusions";
    const summary = total + (count === 1 ? " inherits" : " inherit") + " the parent’s tools" +
                    (limited ? exclusions : "");
    return [{ agent, summary, evidence }];
}

// Compare the tool sets themselves. Different records can both mean every tool.
function sharedFileFindings(agents, differences, rules) {
    const findings = [];
    for (const file of recordsWith(differences, "source")) {
        const sets = new Map();
        if (!Array.isArray(file.groups)) continue;
        for (const group of file.groups.filter(isObject)) {
            const readers = agentNamesIn(group.agents).filter((a) => agents.includes(a));
            const own = rulesAt(group.rules, rules).filter((r) => r.source === file.source && r.status !== "no_effect");
            if (!readers.length || !own.length) continue;
            const set = toolSet(own, true);
            if (!sets.has(set.key)) sets.set(set.key, { ...set, readers: [] });
            sets.get(set.key).readers.push(...readers);
        }
        if (sets.size < 2) continue;
        const parts = [];
        const evidence = [];
        for (const set of sets.values()) {
            const names = set.readers.join(", ");
            parts.push(names + " — " + set.summary);
            for (const record of set.rules) {
                const text = inheritsTools(record) ? inheritanceReason(record, set.readers[0]) : toolWord(record);
                const label = record.implicit ? names : names + " · " + ruleMeaning(record);
                evidence.push({ record, label, text });
            }
        }
        const subject = shortFileName(file.source) + " (" + evidence[0].record.scope + ")";
        findings.push({ subject, summary: parts.join(" · "), evidence });
    }
    return findings;
}

// A missing rule leaves the decision open. Only compare explicit decisions here.
function decisionFindings(agents, comparisons, rules) {
    const findings = [];
    for (const comparison of recordsWith(comparisons, "subject")) {
        if (!comparison.differs) continue;
        const decisions = [["denied", "deny"], ["asked", "ask"], ["allowed", "allow"]];
        if (decisions.filter(([field]) => agentNamesIn(comparison[field]).length).length < 2) continue;
        const matching = rulesAt(comparison.rules, rules);
        const parts = [];
        const evidence = [];
        for (const [field, decision] of decisions) {
            const readers = agentNamesIn(comparison[field]).filter((a) => agents.includes(a));
            for (const agent of readers) {
                const own = matching.filter((r) => appliesTo(r, agent) && r.decision === decision && r.status !== "no_effect");
                if (!own.length) continue;
                const trust = own.every((r) => r.status === "needs_trust") ? " after trust" : "";
                const word = own.every((r) => r.effect === "availability") ? ruleMeaning(own[0]) : DECISION_WORDS[decision];
                parts.push(agent + " — " + word + trust);
                for (const record of own) evidence.push({ record, label: agent + " · " + ruleMeaning(record) });
            }
        }
        if (new Set(evidence.map((e) => e.record.decision)).size < 2) continue;
        const missing = agentNamesIn(comparison.none).filter((a) => agents.includes(a));
        if (missing.length) parts.push(missing.join(", ") + " — no rule");
        const kind = [comparison.target, comparison.action].filter(Boolean).join(" ");
        const subject = comparison.subject + " (" + kind + ")";
        findings.push({ subject, summary: parts.join(" · "), evidence });
    }
    return findings;
}

function permissionFindings(agents, rules, modes, hooks, servers, data, byPath) {
    const box = element("section", "", "permission-findings");
    box.appendChild(element("h4", "Findings", "permission-heading"));
    const conflicts = Array.isArray(data.conflicts) ? data.conflicts.filter(isObject) : [];
    const grants = Array.isArray(data.broad_grants) ? data.broad_grants.filter(isObject) : [];
    function section(title, rows) {
        if (rows.length === 0) return;
        const part = document.createElement("div");
        part.append(element("h5", title), limitedList(rows, (row) => findingRow(row, byPath), 3));
        box.appendChild(part);
    }
    const broad = [];
    const inherited = [];
    const trust = [];
    for (const agent of agents) {
        const covered = new Set(conflicts.filter((c) => agentNamesIn(c.agents).includes(agent))
                                         .map((c) => rules[c.covered]));
        broad.push(...broadFindings(agent, grants, rules, covered));
        inherited.push(...inheritedFindings(agent, rules, modes, covered));
        trust.push(...trustFindings(agent, rules, modes, hooks, servers, covered));
    }
    section("Broad grants", broad);
    section("Inherited tools", inherited);
    section("Shared files with different rules", sharedFileFindings(agents, data.file_differences, rules));
    section("Different decisions", decisionFindings(agents, data.comparisons, rules));
    section("Requires trust", trust);
    section("Overridden grants", agents.flatMap((a) => soleFindings(a, conflicts, rules)));
    if (box.children.length === 1) {
        box.appendChild(note("No findings in the declarations compared."));
    }
    if (data.conflicts_cut) box.appendChild(note("The conflict list was cut short. Some overrides may be missing."));
    return box;
}

// ---- What each agent may do

// The table: one column per agent, one row per thing the repository decides about, in
// sections (denied, asks first, allowed, subagents and skills, hooks and servers).
function agentComparison(agents, rules, modes, hooks, servers, comparisons) {
    const box = document.createElement("div");
    box.className = "permission-comparison";
    box.appendChild(element("h4", "What each agent may do", "permission-heading"));
    if (agents.length > 1) {
        const legend = element("p", "", "analytics-note");
        const sample = element("span", "", "permission-differs-sample");
        sample.setAttribute("aria-hidden", "true");
        legend.append(sample, "Rows with a yellow bar on the left indicate a difference between agents.");
        box.appendChild(legend);
    }

    const table = document.createElement("table");
    table.className = "stats-table permission-matrix";
    const head = table.createTHead().insertRow();
    for (const text of ["", ...agents]) {
        const th = element("th", text);
        th.scope = "col";
        head.appendChild(th);
    }
    const body = table.createTBody();

    const subjects = subjectRows(agents, rules, comparisons);
    const strict = (decision) => subjects.filter((row) => row.strictest === decision);
    addSection(body, agents, "Denied", strict("deny"));
    addSection(body, agents, "Asks first", strict("ask"));
    addSection(body, agents, "Allowed", gatherAllowed(strict("allow")));
    addSection(body, agents, "Subagents' tools", subagentToolRows(agents, rules));
    addSection(body, agents, "Skills and commands", skillToolRows(agents, rules));
    addSection(body, agents, "Hooks", recordRows(agents, hooks, hookKey, hookLabel, "runs this hook"));
    addSection(body, agents, "MCP servers", recordRows(agents, servers, serverKey, serverLabel, "has this server"));
    addSection(body, agents, "Modes", recordRows(agents, modes, modeKey, modeLabel, "uses this setting"));
    box.appendChild(table);

    box.appendChild(note("✓ the row applies to that agent: denied, asks first or allowed, as its section says; " +
                         "elsewhere, it gets those tools, rules, hooks, servers or settings. — nothing in the " +
                         "repository: the agent's defaults and the user's settings decide."));
    return box;
}

// A section's heading row, then its rows; nothing if it has none. A row with no cell (it
// only applies to agents the repository has no files for) is left out.
function addSection(body, agents, title, allRows) {
    const rows = allRows.filter((row) => row.cells.size > 0);
    if (rows.length === 0) return;
    const head = body.insertRow();
    head.className = "permission-section";
    const th = element("th", title);
    th.colSpan = agents.length + 1;
    th.scope = "colgroup";
    head.appendChild(th);
    for (const row of rows.slice(0, PERMISSION_ROWS)) body.appendChild(matrixRow(agents, row));
    if (rows.length <= PERMISSION_ROWS) return;

    // "Show all N": a row whose button puts the other rows in its place.
    const moreRow = body.insertRow();
    const cell = moreRow.insertCell();
    cell.colSpan = agents.length + 1;
    const more = element("button", "Show all " + rows.length, "text-button");
    more.type = "button";
    more.addEventListener("click", () => {
        for (const row of rows.slice(PERMISSION_ROWS)) body.insertBefore(matrixRow(agents, row), moreRow);
        moreRow.remove();
    });
    cell.appendChild(more);
}

// row: { label: node, title, cells: Map agent -> { text, trust, tick } }. A cell with tick
// (what the tick means, read out: "denied") shows a tick instead of its text.
function matrixRow(agents, row) {
    const tr = document.createElement("tr");
    const texts = new Set(agents.map((agent) => cellKey(row.cells.get(agent))));
    if (texts.size > 1) tr.className = "permission-differs";
    const th = document.createElement("th");
    th.scope = "row";
    const label = element("span", "", "permission-subject");
    label.append(row.label);
    th.appendChild(label);
    if (row.title) th.title = row.title;
    tr.appendChild(th);
    for (const agent of agents) {
        const value = row.cells.get(agent);
        const td = document.createElement("td");
        if (!value) {
            const none = element("span", "—", "permission-none");
            none.title = "No rule in the repository";
            td.append(none);
        } else {
            if (value.tick) td.append(tickMark(value.tick));
            else td.append(value.text);
            if (value.trust) td.append(element("span", TRUST_TEXT, "permission-trust"));
        }
        tr.appendChild(td);
    }
    return tr;
}

// "✓", read out as what it means: "denied", "gets these tools".
function tickMark(meaning) {
    const tick = element("span", "✓", "permission-tick");
    tick.setAttribute("role", "img");
    tick.setAttribute("aria-label", meaning);
    tick.title = capitalize(meaning);
    return tick;
}

function cellKey(value) {
    return value ? value.text + (value.trust ? " " + TRUST_TEXT : "") : "";
}

// "tool  subject  target", e.g. "Read  .env  file", or without a tool "~/.cache/uv  file
// write access". A tool on its own ("Bash", subject "*") shows only the tool.
function subjectLabel(target, subject, action, tool) {
    const label = document.createDocumentFragment();
    if (tool) label.append(element("code", tool, "permission-pattern"));
    if (!tool || subject !== "*") {
        label.append(element("code", subject === "*" ? "everything" : subject, "permission-pattern"));
    }
    label.append(element("span", target, "permission-target"));
    if (!tool && action) label.append(element("span", target === "file" ? action + " access" : action, "permission-action"));
    return label;
}

// The tool a pattern names: "Read(./.env)" -> "Read", "Bash" -> "Bash"; "" for a path,
// host or command written without a tool ("~/.cache/uv", ["git","push"]).
function toolNameOf(rule) {
    const named = /^([A-Za-z_][A-Za-z0-9_.-]*)\(/.exec(rule.pattern);
    if (named) return named[1];
    const bare = subjectsOfRule(rule).includes("*") && /^[A-Za-z_][A-Za-z0-9_-]*$/.test(rule.pattern);
    return bare ? rule.pattern : "";
}

function subjectsOfRule(rule) {
    return Array.isArray(rule.subjects) ? rule.subjects : [];
}

// One row per subject the server compared: what each agent decides, from the whole-agent
// rules written for it and those that cover it, and its strictest decision.
function subjectRows(agents, rules, comparisons) {
    return (Array.isArray(comparisons) ? comparisons : [])
        .filter((c) => isObject(c) && typeof c.subject === "string")
        .map((c) => ({ target: String(c.target), subject: c.subject, action: c.action, rules: rulesAt(c.rules, rules) }))
        .filter((group) => group.rules.length > 0)
        .map((group) => subjectRow(agents, group));
}

function subjectRow(agents, group) {
    const cells = new Map();
    let strictest = "allow";
    for (const agent of agents) {
        const own = group.rules.filter((r) => appliesTo(r, agent));
        if (own.length === 0) continue;
        const decision = own.reduce((d, r) => (STRICTNESS[r.decision] > STRICTNESS[d] ? r.decision : d), "allow");
        const decided = own.filter((r) => r.decision === decision);
        cells.set(agent, { text: DECISION_WORDS[decision], decision,
                           trust: decided.every((r) => r.status === "needs_trust") });
        if (STRICTNESS[decision] > STRICTNESS[strictest]) strictest = decision;
    }
    // In the row's section (its strictest decision), a cell with that decision is a tick.
    for (const value of cells.values()) {
        if (value.decision === strictest) Object.assign(value, { text: "✓", tick: DECISION_WORDS[strictest] });
    }
    // The tool only when every rule names the same one.
    const tools = [...new Set(group.rules.map(toolNameOf))];
    return {
        label: subjectLabel(group.target, group.subject, group.action,
                            tools.length === 1 ? tools[0] : ""),
        title: writtenAs(group.rules),
        cells,
        strictest,
        target: group.target,
        action: group.action,
        subject: group.subject,
    };
}

// "Read(./.env) in .claude/settings.json", one line per rule.
function writtenAs(rules) {
    return rules.map((r) => r.pattern + " in " + r.source).join("\n");
}

// Allowed subjects with the same target and the same cells in one row:
// "~/.cache/flox and 5 more" when Codex alone may write to six folders.
function gatherAllowed(rows) {
    const gathered = new Map();
    for (const row of rows) {
        const key = row.target + "\n" + row.action + "\n" + [...row.cells].map(([agent, value]) => agent + ":" + cellKey(value)).join();
        if (!gathered.has(key)) gathered.set(key, []);
        gathered.get(key).push(row);
    }
    return [...gathered.values()].map((group) => {
        if (group.length === 1) return group[0];
        const first = group[0];
        const label = document.createDocumentFragment();
        label.append(first.label, element("span", "and " + (group.length - 1) + " more", "permission-more-subjects"));
        return { ...first, label, title: group.map((row) => row.title).join("\n") };
    });
}

// The parts of a set of rules, in the order shown, with the word before their tools.
const SET_PARTS = [
    { effect: "availability", decision: "allow", word: "only" },
    { effect: "availability", decision: "deny", word: "except" },
    { effect: "permission", decision: "allow", word: "pre-approved" },
    { effect: "permission", decision: "ask", word: "asks first" },
    { effect: "permission", decision: "deny", word: "refused" },
];

// One row per set of tools that subagents get. Cursor ignores the "tools" of Claude's
// subagents, so its cell says "every tool" where the others get a tick.
function subagentToolRows(agents, rules) {
    const toolRules = rules.filter((r) => r.scope === "subagent" && r.effect === "availability");
    return toolSetRows(agents, toolRules, "gets these tools", false);
}

// One row per set of rules that skills and commands give while they run: tools pre-approved,
// refused, or for a prompt file, the only tools it has.
function skillToolRows(agents, rules) {
    return toolSetRows(agents, rules.filter((r) => r.scope === "skill" || r.scope === "command"),
                       "gets these rules", true);
}

// Files with the same rules for each agent share a row: the rules most agents get, the
// files, and per agent a tick when it gets those rules, or the rules it gets instead.
// wordForTools: write "only" before a list of available tools (not needed under "Subagents' tools").
function toolSetRows(agents, scopedRules, tickMeaning, wordForTools) {
    const rows = new Map();
    for (const [source, list] of groupBySource(scopedRules.filter((r) => r.status !== "no_effect"))) {
        const sets = new Map();
        for (const agent of agents) {
            const own = list.filter((r) => appliesTo(r, agent));
            if (own.length > 0) sets.set(agent, toolSet(own, wordForTools));
        }
        if (sets.size === 0) continue;
        const main = mostCommonSet([...sets.values()]);
        const key = [...sets].map(([agent, set]) => agent + "=" + set.key).join("|") + "|" + main.key +
                    "|" + main.rules.some(inheritsTools);
        if (!rows.has(key)) rows.set(key, { main, sets, sources: [], scopes: new Set() });
        rows.get(key).sources.push(source);
        rows.get(key).scopes.add(list[0].scope);
    }
    return [...rows.values()].map(({ main, sets, sources, scopes }) => {
        const cells = new Map();
        for (const [agent, set] of sets) {
            cells.set(agent, set.key === main.key ? { text: "✓", tick: tickMeaning } : { text: set.summary });
        }
        const label = document.createDocumentFragment();
        label.append(toolSetLabel(main, wordForTools),
                     fileNames(sources, scopes.size === 1 ? [...scopes][0] : "file"));
        return { label, title: sources.join("\n"), cells };
    });
}

// The parts of a set that have rules: [{ part, rules }], in SET_PARTS order.
function setParts(rules) {
    return SET_PARTS.map((part) => ({ part, rules: rules.filter((r) => r.effect === part.effect &&
                                                                      r.decision === part.decision) }))
                    .filter((entry) => entry.rules.length > 0);
}

// "every tool", "no tools" or the pattern.
function toolWord(rule) {
    if (rule.pattern !== "*") return rule.pattern;
    if (inheritsTools(rule)) return "inherited tools";
    return rule.decision === "deny" ? "no tools" : "every tool";
}

// The rules a file gives one agent: a key to compare, a short summary, the rules.
// Read, Grep -> summary "Read, Grep"; pre-approved Bash, refused Grep -> "pre-approved Bash; refused Grep"
function toolSet(rules, wordForTools) {
    const sorted = [...rules].sort((a, b) => a.pattern.localeCompare(b.pattern));
    const key = JSON.stringify(sorted.map((r) => [r.effect, r.decision, r.pattern]));
    const summary = setParts(sorted).map(({ part, rules: list }) => {
        const names = list.map(toolWord);
        const shown = names.length > 4 ? names.slice(0, 4).join(", ") + " +" + (names.length - 4) : names.join(", ");
        const word = part.word === "only" && !wordForTools ? "" : part.word;
        return list.every((r) => r.pattern === "*") || !word ? shown : word + " " + shown;
    }).join(" · ");
    return { key, summary, rules: sorted };
}

// The set most agents get, the first agent's if tied.
function mostCommonSet(sets) {
    const counts = new Map();
    for (const set of sets) counts.set(set.key, (counts.get(set.key) || 0) + 1);
    let best = sets[0];
    for (const set of sets) if (counts.get(set.key) > counts.get(best.key)) best = set;
    return best;
}

// The rules of a set as tool chips, each part after its word: "pre-approved  Bash  Read
// refused  Grep"; "inherited tools".
function toolSetLabel(set, wordForTools) {
    const label = document.createDocumentFragment();
    for (const { part, rules } of setParts(set.rules)) {
        const onlyEvery = rules.every((r) => r.pattern === "*");
        if (!onlyEvery && (part.word !== "only" || wordForTools)) {
            label.appendChild(element("span", part.word, "permission-action"));
        }
        for (const rule of rules) label.appendChild(rule.pattern === "*" ? rulePart(rule)
                                                       : element("code", rule.pattern, "permission-pattern"));
    }
    return label;
}

// "2 subagents: access-control, resource-duplication", at most three names. A skill is
// named by its folder (".claude/skills/commit/SKILL.md" -> "commit"), other files by name.
function shortFileName(source) {
    const parts = source.split("/");
    const last = parts.pop();
    if (last === "SKILL.md" && parts.length > 0) return parts.pop();
    return last.replace(/(\.agent|\.chatmode|\.prompt)?\.(md|toml)$/, "");
}

function fileNames(sources, noun) {
    const names = sources.map(shortFileName);
    const shown = names.length > 3 ? names.slice(0, 3).join(", ") + " +" + (names.length - 3) : names.join(", ");
    return element("span", plural(sources.length, noun) + ": " + shown, "permission-more-subjects");
}

function groupBySource(records) {
    const bySource = new Map();
    for (const record of records) {
        if (!bySource.has(record.source)) bySource.set(record.source, []);
        bySource.get(record.source).push(record);
    }
    return bySource;
}

// Rows of hooks, MCP servers or modes: one per record, those alike in several files (by
// keyOf) sharing a row. Per agent a tick when it applies, with "after user trusts the repo"
// when it needs trust, or "turned off" for a server another file turns off.
function recordRows(agents, records, keyOf, labelOf, tickMeaning) {
    const groups = new Map();
    for (const record of records.filter((r) => r.status !== "no_effect")) {
        const key = keyOf(record);
        if (!groups.has(key)) groups.set(key, []);
        groups.get(key).push(record);
    }
    return [...groups.values()].map((list) => {
        const cells = new Map();
        for (const agent of agents) {
            const own = list.filter((r) => appliesTo(r, agent));
            if (own.length === 0) continue;
            const trust = own.every((r) => r.status === "needs_trust");
            const off = own.every((r) => Array.isArray(r.disabled_for) && r.disabled_for.includes(agent));
            cells.set(agent, off ? { text: "turned off", trust: false } : { text: "✓", tick: tickMeaning, trust });
        }
        const label = document.createDocumentFragment();
        label.append(labelOf(list[0]));
        const scoped = [...new Set(list.filter((r) => r.scope !== "agent").map((r) => r.source))];
        if (scoped.length > 0) label.append(fileNames(scoped, list.find((r) => r.scope !== "agent").scope));
        return { label, title: recordTitle(list), cells };
    });
}

// Where the records are, with their notes and what turns them off: one line each.
function recordTitle(list) {
    return list.map((r) => {
        let line = r.source;
        if (typeof r.note === "string" && r.note) line += ": " + r.note;
        const by = Array.isArray(r.disabled_by) ? r.disabled_by.filter((b) => typeof b === "string") : [];
        if (by.length > 0) line += " (turned off by " + by.join(", ") + ")";
        return line;
    }).join("\n");
}

function hookKey(hook) {
    return [hook.scope, hook.event, hook.matcher, hook.condition, hook.run].join("\n");
}

// "PreToolUse  Bash  if Bash(git *)  runs  scripts/guard.sh"; "every tool" without a matcher.
function hookLabel(hook) {
    const label = document.createDocumentFragment();
    label.append(element("span", hook.event, "permission-event"),
                 hook.matcher ? element("code", hook.matcher, "permission-pattern")
                              : element("span", "every tool", "permission-action"));
    if (hook.condition) label.append(element("span", "if", "permission-action"),
                                     element("code", hook.condition, "permission-pattern"));
    if (typeof hook.run === "string" && hook.run) {
        label.append(element("span", "runs", "permission-action"), element("code", hook.run, "permission-pattern"));
    }
    return label;
}

function serverKey(server) {
    return [server.scope, server.name, server.remote, server.run].join("\n");
}

// "github  local  npx -y server-github"
function serverLabel(server) {
    const label = document.createDocumentFragment();
    label.append(element("span", server.name, "permission-event"),
                 element("span", server.remote === true ? "remote" : "local", "permission-target"));
    if (typeof server.run === "string" && server.run) label.append(element("code", server.run, "permission-pattern"));
    return label;
}

function modeKey(mode) {
    return [mode.scope, mode.key, mode.value].join("\n");
}

// "sandbox_workspace_write.network_access = false"
function modeLabel(mode) {
    return element("code", mode.key + " = " + (typeof mode.value === "string" ? mode.value : ""), "permission-pattern");
}

// ---- Conflicts, no effect

// A rule within a list: "tools Read", "inherited tools", "refused Bash".
function rulePart(rule) {
    const part = document.createElement("span");
    part.className = "permission-part";
    if (rule.effect !== "availability" || (rule.decision !== "allow" && rule.pattern !== "*")) {
        part.appendChild(element("span", ruleMeaning(rule), "permission-action"));
    }
    if (rule.pattern === "*") part.appendChild(element("span", toolWord(rule), "permission-every"));
    else part.appendChild(element("code", rule.pattern, "permission-pattern"));
    if (rule.implicit && rule.note) part.title = capitalize(rule.note) + ".";
    return part;
}

// Rules that never apply because a stricter one covers them, or a note that there are none.
function conflictList(conflicts, cut, rules, byPath) {
    const list = (Array.isArray(conflicts) ? conflicts : [])
        .filter((c) => isObject(c) && rules[c.stricter] !== undefined && rules[c.covered] !== undefined);
    const heading = element("h4", "Conflicts" + (list.length > 0 ? " (" + list.length + (cut ? "+" : "") + ")" : ""),
                            "permission-heading");
    if (list.length === 0) {
        return [heading, note("None: no rule is overridden by a stricter one for the same agent. Compared: shell " +
                              "commands, tools and MCP tools, and paths and hosts written the same way.")];
    }
    const items = limitedList(list, (conflict) => {
        const covered = rules[conflict.covered];
        const stricter = rules[conflict.stricter];
        const fileOf = (rule) => pathLink(byPath.get(rule.source) || { path: rule.source });
        const item = document.createElement("li");
        item.className = "permission-row";
        const line = document.createElement("div");
        line.className = "permission-line reference-head";
        line.append(element("code", covered.pattern, "permission-pattern"),
                    element("span", coveredWord(covered) + " in", "permission-action"), fileOf(covered),
                    element("span", stricter.decision === "deny" ? "but denied by" : "but asked about by",
                            "permission-action"),
                    element("code", stricter.pattern, "permission-pattern"),
                    element("span", "in", "permission-action"), fileOf(stricter),
                    agentList(agentNamesIn(conflict.agents)));
        item.appendChild(line);
        return item;
    });
    const result = [heading, note("A stricter rule wins (deny over ask over allow), so these rules never apply " +
                                  "for the agents named.")];
    result.push(items);
    if (cut) result.push(note("Only the first conflicts are listed."));
    return result;
}

// What a covered rule was meant to do: "pre-approved", "listed in tools", "allowed", "asks first".
function coveredWord(rule) {
    if (rule.effect === "availability") return "listed in tools";
    if (rule.decision === "ask") return "asks first";
    return rule.scope === "agent" ? "allowed" : "pre-approved";
}

// Settings the agents ignore in a project file, with why.
function noEffectList(rules, modes, hooks, servers, byPath) {
    const records = [
        ...rules.map((r) => ({ label: ruleMeaning(r), text: r.pattern, record: r })),
        ...modes.map((m) => ({ label: "mode", text: m.key + " = " + m.value, record: m })),
        ...hooks.map((h) => ({ label: "hook", text: h.event + ": " + h.run, record: h })),
        ...servers.map((s) => ({ label: "MCP server", text: s.name, record: s })),
    ].filter((entry) => entry.record.status === "no_effect");
    if (records.length === 0) return [];
    return [
        element("h4", "No effect (" + records.length + ")", "permission-heading"),
        note("Declared, but the agent ignores it in a project file."),
        limitedList(records, ({ label, text, record }) => {
            const item = document.createElement("li");
            item.className = "permission-row no-effect";
            const line = document.createElement("div");
            line.className = "permission-line reference-head";
            line.append(element("span", label, "permission-label"), element("code", text, "permission-pattern"),
                        pathLink(byPath.get(record.source) || { path: record.source }),
                        agentList(agentNamesIn(record.applies_to)));
            item.appendChild(line);
            if (typeof record.note === "string" && record.note) {
                item.appendChild(element("p", capitalize(record.note) + ".", "permission-note"));
            }
            return item;
        }),
    ];
}

// Up to PERMISSION_ROWS rows, then a "Show all" button that adds the others.
function limitedList(items, buildRow, limit = PERMISSION_ROWS) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const item of items.slice(0, limit)) list.appendChild(buildRow(item));
    if (items.length <= limit) return list;

    const more = element("button", "Show all " + items.length, "text-button permission-more");
    more.type = "button";
    more.addEventListener("click", () => {
        for (const item of items.slice(limit)) list.appendChild(buildRow(item));
        more.remove();
    });
    const wrap = document.createElement("div");
    wrap.append(list, more);
    return wrap;
}

// "Claude · Copilot", in the accent color.
function agentList(agents) {
    return element("span", agents.join(" · "), "permission-agents");
}

// What a rule does: "allowed", "asks first", "refused", or for a list of tools, "available"
// and "not available".
function ruleMeaning(rule) {
    if (rule.effect === "availability") return rule.decision === "deny" ? "not available" : "available";
    if (rule.decision === "ask") return "asks first";
    return rule.decision === "deny" ? "refused" : "allowed";
}

function permissionBadge(label, className, hint) {
    const badge = element("span", label, "permission-badge " + className);
    if (hint) badge.title = hint;
    return badge;
}

// Closed: every file read, those with a problem first (too large, not valid, statements
// not read), each with its type.
function permissionFiles(files) {
    const unreadOf = (f) => (Array.isArray(f.unread) ? f.unread.filter((u) => typeof u === "string") : []);
    const problem = (f) => f.too_large === true || f.read === false || f.ok === false || unreadOf(f).length > 0;
    const sorted = [...files].sort((a, b) => Number(problem(b)) - Number(problem(a)) || a.path.localeCompare(b.path));
    const withProblems = files.filter(problem).length;

    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of sorted) {
        const item = document.createElement("li");
        const head = document.createElement("div");
        head.className = "reference-row reference-head";
        head.appendChild(pathLink(file));
        if (typeof file.type === "string") {
            const type = element("span", "", "mirror-detail");
            type.append(typeSwatch(file.type), file.type);
            head.appendChild(type);
        }
        if (file.too_large === true) head.appendChild(permissionBadge("too large", "off", "Larger than 256 KiB: not read."));
        else if (file.read === false) head.appendChild(permissionBadge("couldn't be read", "off", "GitHub didn't send it."));
        else if (file.ok === false) head.appendChild(permissionBadge("not valid", "off", "Not valid in its format."));
        item.appendChild(head);

        const unread = unreadOf(file);
        if (unread.length > 0) {
            const details = document.createElement("details");
            details.className = "chart-data reference-all";
            details.appendChild(element("summary", plural(unread.length, "statement") + " not read"));
            const lines = document.createElement("ul");
            lines.className = "reference-list";
            for (const entry of unread) lines.appendChild(element("li", entry, "permission-note"));
            details.appendChild(lines);
            item.appendChild(details);
        }
        list.appendChild(item);
    }

    const group = document.createElement("details");
    group.className = "chart-data";
    group.append(element("summary", plural(files.length, "file") + " read" +
                                    (withProblems > 0 ? " · " + withProblems + " with a problem" : "")), list);
    return group;
}

// ---- When each type was introduced -------------------------------------------------
// Reads data.introductions from /api/getcommits, as written by
// agentlens_server/analytics/introductions.cpp, oldest first:
//   [{ type, path, sha, date, complete }]
// complete is false when some history of that type's files is missing: it may be older.
// The commits are fetched the first time the Timeline tab shows, once per analysis.

const introductions = { box: null, repo: "", branch: "", loaded: false, request: 0 };

function introductionsBox(repo, branch) {
    const box = document.createElement("div");
    box.className = "introductions";
    Object.assign(introductions, { box, repo, branch, loaded: false });
    introductions.request++;   // a reply for the previous analysis is ignored
    return box;
}

async function loadIntroductions() {
    const { box, repo } = introductions;
    if (!box || !repo || introductions.loaded) return;
    introductions.loaded = true;
    const request = introductions.request;
    box.replaceChildren(waiting("Loading commits for " + repo + "…", true));

    let content;
    try {
        const data = await getCommits(repo);
        content = introductionsContent(Array.isArray(data.introductions) ? data.introductions : []);
    } catch (err) {
        introductions.loaded = false;   // try again next time the tab shows
        content = [element("p", err.message, "analytics-note error")];
    }
    if (request === introductions.request) box.replaceChildren(...content);
}

// The timeline: one row per type, oldest first, with a bar from the day it was introduced
// to today. Each date links to its commit.
function introductionsContent(list) {
    const known = list.filter((i) => isObject(i) && typeof i.type === "string" && !isNaN(new Date(i.date)));
    if (known.length === 0) return [note("No commits found for the configuration files.")];

    const content = [timelineChart(known)];
    if (known.some((i) => i.complete === false)) {
        content.push(note("Some history was cut off: a dashed line means the type may be older than shown."));
    }
    content.push(note("The oldest commit of each type's files on " + (introductions.branch || "the default branch") +
                      ". Only files that are there today count; renamed or deleted files are not followed."));
    return content;
}

// Rows of [type] [date] [bar to today], over a time axis from the first introduction to
// today. The bars are HTML, placed in percent of the axis, so they follow the card's width.
function timelineChart(list) {
    const start = new Date(list[0].date).getTime();
    const end = Math.max(Date.now(), start + 86400000);   // at least a day wide
    const at = (time) => ((time - start) / (end - start)) * 100 + "%";
    const ticks = timeTicks(start, end);

    const chart = document.createElement("ol");
    chart.className = "timeline";
    chart.setAttribute("aria-label", "When each configuration type was introduced");
    for (const intro of list) {
        const date = new Date(intro.date);
        const row = document.createElement("li");
        row.className = "timeline-row";
        row.title = intro.type + ": first commit " + FULL_DATE.format(date) + ", " + intro.path;

        const label = element("span", "", "timeline-type");
        label.append(typeSwatch(intro.type), intro.type);

        const track = element("span", "", "timeline-track");
        track.setAttribute("aria-hidden", "true");   // the date beside it says the same
        for (const tick of ticks) {
            const line = element("span", "", "timeline-grid");
            line.style.left = at(tick.time);
            track.appendChild(line);
        }
        if (intro.complete === false) {
            // Cut-off history: it may have started anywhere before the bar.
            const maybe = element("span", "", "timeline-maybe");
            maybe.style.right = "calc(100% - " + at(date.getTime()) + ")";
            maybe.style.borderColor = typeColor(intro.type);
            track.appendChild(maybe);
        }
        const bar = element("span", "", "timeline-bar");
        bar.style.left = at(date.getTime());
        bar.style.background = typeColor(intro.type);
        track.appendChild(bar);

        row.append(label, commitLink(intro, introDate(intro)), track);
        chart.appendChild(row);
    }

    // The axis: tick labels under the tracks, and "Today" at the right end.
    const axis = document.createElement("li");
    axis.className = "timeline-row timeline-axis";
    axis.setAttribute("aria-hidden", "true");
    const labels = element("span", "", "timeline-track");
    for (const tick of ticks) {
        const text = element("span", tick.label, "timeline-tick");
        text.style.left = at(tick.time);
        labels.appendChild(text);
    }
    labels.appendChild(element("span", "Today", "timeline-tick timeline-today"));
    axis.append(element("span", ""), element("span", ""), labels);
    chart.appendChild(axis);
    return chart;
}

// Up to about 6 ticks between start and end: on each January 1st when the range is long,
// otherwise on the 1st of every 1, 2, 3 or 6 months. Ticks too close to "Today" are dropped.
function timeTicks(start, end) {
    const months = (end - start) / (30.44 * 86400000);
    const step = months > 30 ? 12 : [1, 2, 3, 6].find((m) => months / m <= 6) || 12;
    const first = new Date(start);
    let year = first.getUTCFullYear();
    let month = first.getUTCMonth() + 1;   // the next 1st of a month
    if (step === 12) { year += 1; month = 0; }
    else month = Math.ceil(month / step) * step;

    const ticks = [];
    for (let time = Date.UTC(year, month, 1); time < end; time = Date.UTC(year, month += step, 1)) {
        if ((end - time) / (end - start) < 0.08) break;   // leave room for "Today"
        const date = new Date(time);
        const label = step === 12 || date.getUTCMonth() === 0
            ? String(date.getUTCFullYear())
            : MONTH.format(date);
        ticks.push({ time, label });
    }
    return ticks;
}

const MONTH = new Intl.DateTimeFormat(undefined, { month: "short", timeZone: "UTC" });

// "Mar 2, 2025", or "by May 11, 2026" when its history was cut off: it may be older.
function introDate(intro) {
    return (intro.complete === false ? "by " : "") + FULL_DATE.format(new Date(intro.date));
}

function commitLink(intro, text) {
    const url = "https://github.com/" + introductions.repo + "/commit/" + encodeURIComponent(intro.sha || "");
    const link = safeLink(intro.sha ? url : "", text, "intro-date");
    if (intro.sha) link.title = "Commit " + intro.sha.slice(0, 7);
    return link;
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

// The files a tab looks at, shown the same way at the top of each tab that doesn't read
// every configuration file: "Scope", what it reads, then why the others are left out.
// types: type names ("Context", "Rule"), each shown after its color dot, or a description
// when the scope isn't a set of types ("Markdown files of every type").
function scopeNote(types, reason) {
    const box = document.createElement("p");
    box.className = "scope-note";
    box.appendChild(element("span", "Scope", "scope-label"));
    if (typeof types === "string") {
        box.appendChild(element("span", types, "scope-type"));
    } else {
        for (const type of types) {
            const chip = element("span", "", "scope-type");
            chip.append(typeSwatch(type), type);
            box.appendChild(chip);
        }
    }
    if (reason) box.appendChild(element("span", reason, "scope-reason"));
    return box;
}

// ---- Distribution charts ---------------------------------------------------------

const MAX_BINS = 8;

// Files per size range. Each range is twice as wide as the one before (1–2 KB,
// 2–4 KB, ...) because config files span orders of magnitude: with equal widths
// nearly every file would land in the first range.
function sizeChart(files) {
    // Symlinks are left out, as in the server's size statistics: their size is a path's length.
    const sizes = files.filter((f) => f.symlink !== true).map((f) => f.size).filter(isCount);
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
