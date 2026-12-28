import { activityGrid } from "../charts/activity-grid.js";
import { commitChart, periodTable } from "../charts/commit-chart.js";
import { commitPeriods } from "../shared/dates.js";
import { element, note } from "../shared/dom.js";
import { NUMBER, isObject, plural } from "../shared/formatting.js";
import { groupByType, typeColor, typeSwatch } from "../shared/types.js";

export function commitsPanel(commits, byFile, maintenanceFiles) {
    // A file added after the analysis has no type yet: it goes under "Other".
    for (const f of byFile) f.type = maintenanceFiles.get(f.path)?.type || "Other";
    // Every type's chart starts at the repository's first commit, so they can be compared.
    const from = Math.min(...commits.map((c) => c.date.getTime()));

    const view = document.createElement("div");
    view.className = "maintenance-view";
    const showType = (type) => view.replaceChildren(...maintenanceView(commits, byFile, type, from));

    const panel = document.createElement("div");
    const types = groupByType(byFile).map(([type, files]) => [type, files.length]);
    if (types.length > 1) panel.appendChild(typeFilter(types, byFile.length, showType));
    panel.appendChild(view);
    showType(null);
    return panel;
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
export function readCommits(data) {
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
