import { agentList, limitedList } from "../analytics/permissions/lists.js";
import { ruleMeaning, shortFileName } from "../analytics/permissions/rules.js";
import { getJson } from "../shared/api.js";
import { dateText } from "../shared/dates.js";
import { element, note, pathLink, safeLink, textButton } from "../shared/dom.js";
import { capitalize } from "../shared/formatting.js";
import { waiting } from "../shared/loading.js";
import { AGENT_ORDER, scopeNote } from "../shared/types.js";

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

export function historyVerdict(changes) {
    const broader = changes.some((c) => c.direction === "broader");
    const narrower = changes.some((c) => c.direction === "narrower");
    if (broader && narrower) return "Mixed changes to declared access";
    if (broader) return "Broader declared access";
    if (narrower) return "Narrower declared access";
    return changes.length ? "Permission declarations changed" : "No change in comparable permissions";
}

// Show both directions ahead of changes in coverage, including after filtering.
export function historyGroups(rows) {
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

export function historyDecision(record) {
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
