import { buildAnalytics } from "./analytics/analytics.js";
import { typeAnalytics } from "./analytics/overview.js";
import { buildMaintenance } from "./maintenance/maintenance.js";
import { analysisApi, getJson } from "./shared/api.js";
import { element, textButton } from "./shared/dom.js";
import { isObject } from "./shared/formatting.js";
import { scanProgress, waiting } from "./shared/loading.js";
import { groupByType } from "./shared/types.js";
import { buildSummary } from "./summary.js";
import { buildTile } from "./tiles.js";

export function createAnalyzer(results) {
    let current = null;

    return async function analyze(repo) {
        if (current) {
            current.scan.abort();
            for (const card of current.cards) card.dispose();
        }
        const run = { scan: new AbortController(), cards: [] };
        current = run;
        results.replaceChildren(waiting("Analyzing " + repo + "… A large repository can take a while the first time.", false));
        try {
            const url = "/api/analyze?repo=" + encodeURIComponent(repo) + "&preview=1";
            const data = await getJson(url, run.scan.signal);
            if (run !== current) return;
            const notice = showResults(results, data, run);
            if (data.complete === false) continueAnalysis(results, data, run, notice);
        } catch (err) {
            if (run === current) results.replaceChildren(element("p", err.message, "message error"));
        }
    };
}

// Fetch one batch at a time for the commit shown on screen.
export async function finishScan(data, signal, update) {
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

async function continueAnalysis(results, data, run, notice) {
    const scan = new AbortController();
    run.scan = scan;
    const progress = scanProgress(notice, "Partial results. Scanning remaining directories in the background…", scan);
    const message = progress.status;

    let problem = "";
    try {
        const complete = await finishScan(data, scan.signal, (count) => {
            message.textContent = "Partial results. Scanning in the background… " + count.toLocaleString() + " directory listings checked.";
        });
        if (complete && notice.isConnected) {
            showResults(results, complete, run);
            return;
        }
    } catch (err) {
        problem = err.message;
    } finally {
        progress.finish();
    }
    if (!notice.isConnected) return;
    message.textContent = scan.signal.aborted ? "Scan stopped. Showing partial results." : "Showing partial results. " + problem;
    const label = scan.signal.aborted ? "Resume" : "Try again";
    const retry = textButton(label, () => continueAnalysis(results, data, run, notice));
    notice.replaceChildren(message, " ", retry);
}

function showResults(results, data, run) {
    const api = analysisApi(data);
    const files = data.files || [];
    const groups = groupByType(files);
    const analytics = isObject(data.analytics) ? data.analytics : {};
    const refresh = run.cards.length > 0;
    const [previousAnalytics, previousMaintenance] = run.cards;
    for (const card of run.cards) card.dispose();
    run.cards = [
        buildAnalytics(api, analytics, files, groups, previousAnalytics?.state),
        buildMaintenance(api, files, previousMaintenance?.state),
    ];
    const children = [buildSummary(data, files, run.cards.map((card) => card.toggle))];
    const notice = element("div", "", "notice");
    if (data.complete === false) children.push(notice);
    if (refresh) {
        notice.setAttribute("role", "status");
        notice.textContent = "Scan complete. Results now include the full file list.";
        children.push(notice);
    }

    children.push(...run.cards.map((card) => card.element));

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
    for (const card of run.cards) card.restore();
    return notice;
}
