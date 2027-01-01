import { getJson } from "../shared/api.js";
import { dateText } from "../shared/dates.js";
import { element, note, pathLink, safeLink, statusIcon } from "../shared/dom.js";
import { isObject, plural } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { tabs } from "../shared/tabs.js";
import { scopeNote } from "../shared/types.js";
import { referenceData } from "./reference-data.js";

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

const REFERENCE_KIND = { path: "Path", import: "Import", link: "Link", glob: "Rule glob", pattern: "Pattern" };

export function referencesPanel({ repo, query }, state = { tab: 0 }) {
    return lazyPanel("references maintenance-views",
        "Reading the configuration files of " + repo + "… The first time can take a while.",
        (signal) => getJson("/api/references?" + query, signal),
        (data) => referencesContent(referenceData(data), repo, state));
}

// Both views share the scope, coverage warnings and results from one request.
function referencesContent(report, repo, state) {
    const { broken, others, partialTree, incomplete } = report;
    if (!broken.length && !others.length) return [note("No Markdown configuration file to read.")];

    const content = [scopeNote("Markdown files of every type",
                               "Settings, hooks, MCP and other files not written in Markdown aren't read."),
                     note("Paths, links, imports and globs written in the configuration files, checked against " +
                          "the repository's files. Code blocks and example paths are skipped.")];
    if (partialTree) {
        content.push(note("GitHub cut the list of files short, so only the references that were found are sure."));
    } else if (incomplete) {
        content.push(note("Not everything could be checked. Reload to try again."));
    }

    const files = document.createElement("div");
    function showFiles() {
        if (files.childElementCount) return;
        for (const entry of broken) files.appendChild(referenceFileBlock(entry, repo));
        if (others.length) files.appendChild(otherReferenceFiles(others, broken.length > 0));
    }

    const views = tabs("references", [
        { label: "Broken references by commit", panel: referencesByCommit(report, repo) },
        { label: "Broken references by file", panel: files, load: showFiles },
    ], state, "References");
    views.load();
    content.push(views.element);
    return content;
}

function referencesByCommit({ broken, byCommit }, repo) {
    const panel = document.createElement("div");
    if (!broken.length) {
        panel.appendChild(note("No broken references found among the paths that could be checked."));
        return panel;
    }

    const total = broken.reduce((sum, entry) => sum + entry.problems.length, 0);
    const grouped = byCommit.reduce((sum, group) => sum + group.references.length, 0);
    panel.appendChild(note(byCommit.length
        ? "These commits deleted or renamed paths used by two or more current references."
        : "No single commit could be linked to two or more broken references."));
    if (total > grouped) {
        const remaining = total - grouped;
        panel.appendChild(note(plural(remaining, "broken reference") + (remaining === 1 ? " appears" : " appear") +
                               " only in the file view."));
    }
    for (const group of byCommit) panel.appendChild(commitGroup(group, repo));
    return panel;
}

function commitGroup({ sha, date, files, references }, repo) {
    const group = element("details", "", "reference-commit mirror-group");
    const summary = document.createElement("summary");
    summary.append(element("strong", plural(references.length, "reference") + " in " +
                          plural(files.size, "configuration file")), " · ", referenceCommit(sha, repo),
                   " · " + dateText(date));
    group.appendChild(summary);
    group.addEventListener("toggle", () => {
        const list = element("ul", "", "reference-list");
        for (const { file, ref } of references) {
            const item = element("li", "", "reference-row reference-head");
            const target = ref.broken.path || ref.text;
            const change = ref.broken.renamed_to ? target + " → " + ref.broken.renamed_to : target + " (deleted)";
            const link = file.link && Number.isInteger(ref.line) ? file.link + "#L" + ref.line : file.link;
            item.append(pathLink({ path: file.path, link }), element("span", "line " + ref.line, "reference-line"),
                        element("code", change, "reference-text"));
            list.appendChild(item);
        }
        group.appendChild(list);
    }, { once: true });
    return group;
}

function referenceFileBlock(entry, repo) {
    const { file, problems } = entry;
    // Same frame as the mirrored files' blocks.
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head reference-head";
    head.append(pathLink(file), referenceBadge(entry));
    block.appendChild(head);

    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const ref of problems) {
        list.appendChild(referenceItem(ref, file, repo));
    }
    block.appendChild(list);
    block.append(...referenceGroups(entry));
    return block;
}

// Icon and words, never color alone: "2 missing · 1 moved · 1 matching no file".
// The icon is for the worst kind: missing files are the serious case.
function referenceBadge({ missing, moved, noMatch }) {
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
function referenceItem(ref, file, repo) {
    const item = document.createElement("li");
    const head = document.createElement("div");
    head.className = "reference-row";
    head.append(element("span", "line " + ref.line, "reference-line"),
                element("code", ref.text, "reference-text"),
                element("span", (REFERENCE_KIND[ref.kind] || "Path") + " · " + referenceProblem(ref), "mirror-detail"));
    item.appendChild(head);
    if (ref.status === "missing" || ref.status === "moved") item.appendChild(breakageLine(ref, file, repo));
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
function breakageLine(ref, file, repo) {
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
                referenceCommit(broken.sha, repo), " on " + dateText(broken.date));
    const brokeAt = new Date(broken.date).getTime();
    const editedAt = new Date(file.last_change).getTime();
    if (Number.isFinite(brokeAt) && Number.isFinite(editedAt)) {
        line.append(" · ");
        line.appendChild(editedAt > brokeAt
            ? element("strong", "the file was edited after, on " + dateText(file.last_change))
            : document.createTextNode("the file wasn't edited since"));
    }
    return line;
}

function referenceCommit(sha, repo) {
    const url = "https://github.com/" + repo + "/commit/" + encodeURIComponent(sha || "");
    const link = safeLink(sha ? url : "", sha ? sha.slice(0, 7) : "a commit", "intro-date");
    if (sha) link.title = "Commit " + sha;
    return link;
}

// The references that aren't broken, in two closed groups: the ones found, then the ones
// that can't be checked (kept apart: they say nothing about this repository).
function referenceGroups({ count, found, unknown }) {
    if (!count) return [note("No references to files.")];

    const groups = [];
    if (found.length > 0) {
        groups.push(referenceGroup(found.length + " found", found,
            (r) => r.found && r.found !== r.text ? "found at " + r.found : "found"));
    }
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
    for (const entry of files) {
        const block = document.createElement("div");
        block.className = "mirror-group";
        const head = document.createElement("div");
        head.className = "mirror-head reference-head";
        head.appendChild(pathLink(entry.file));
        block.append(head, ...referenceGroups(entry));
        details.appendChild(block);
    }
    return details;
}
