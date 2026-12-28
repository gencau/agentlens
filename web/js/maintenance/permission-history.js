import { agentList, limitedList } from "../analytics/permissions/lists.js";
import { shortFileName } from "../analytics/permissions/rules.js";
import { getJson } from "../shared/api.js";
import { dateText } from "../shared/dates.js";
import { element, note, pathLink, safeLink, textButton } from "../shared/dom.js";
import { waiting } from "../shared/loading.js";
import { scopeNote } from "../shared/types.js";
import { historyAgents, historyDecision, historyForAgent } from "./history-data.js";

// Pin the earlier commit after the first response, including when the server selected it.
export async function fetchHistory(query, base, signal, update) {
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
export function permissionHistoryPanel({ repo, query }) {
    const panel = element("div", "", "permission-history");
    const controls = element("div", "", "history-controls");
    const result = document.createElement("div");
    result.setAttribute("aria-live", "polite");
    const select = document.createElement("select");
    let historyScan = null;
    let started = false;
    panel.append(scopeNote(["Settings", "Subagent", "Skill", "Command", "Hook", "MCP"],
        "Compares permission rules and tool availability at two commits. Modes, hook behavior and server declarations are excluded."),
        controls, result);

    function cancel() {
        historyScan?.abort();
        historyScan = null;
    }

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
        cancel();
        const scan = new AbortController();
        historyScan = scan;
        const stop = textButton("Stop", () => scan.abort());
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
        result.appendChild(textButton(scan.signal.aborted ? "Resume" : "Try again", compare));
    }

    function load() {
        if (started) return;
        started = true;
        return compare();
    }

    select.addEventListener("change", compare);
    return { panel, load, cancel };
}

function historyCommit(repo, commit, withDate) {
    const label = (withDate ? dateText(commit.date) + " · " : "") + commit.sha.slice(0, 7);
    return safeLink("https://github.com/" + repo + "/commit/" + commit.sha, label, "intro-date");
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
    const agents = historyAgents(changes);
    const filter = document.createElement("select");
    filter.setAttribute("aria-label", "Filter permission changes by agent");
    filter.appendChild(element("option", "All agents"));
    for (const agent of agents) filter.appendChild(element("option", agent));
    const heading = element("div", "", "history-controls");
    const title = document.createElement("strong");
    heading.appendChild(title);
    if (agents.length > 1) heading.appendChild(filter);
    function show() {
        const { verdict, groups } = historyForAgent(changes, filter.selectedIndex > 0 ? filter.value : null);
        title.textContent = verdict;
        view.replaceChildren();
        if (!groups.length) return;
        for (const { label, changes: group } of groups) {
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

/** @param {import("./history-data.js").PermissionChange} change */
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
