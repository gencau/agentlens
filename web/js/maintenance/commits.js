import { activityGrid } from "../charts/activity-grid.js";
import { commitChart, periodTable } from "../charts/commit-chart.js";
import { element, note } from "../shared/dom.js";
import { NUMBER, plural } from "../shared/formatting.js";
import { typeColor, typeSwatch } from "../shared/types.js";
import { commitSelection } from "./commit-data.js";
import { jointEdits } from "./joint-edits-data.js";
import { jointEditList } from "./joint-edits.js";

/** @param {ReturnType<typeof import("./commit-data.js").readCommits>} history */
export function commitsPanel(history, repo, byPath) {
    const { byFile, types } = history;
    const joint = byFile.length > 1 ? jointEdits(history) : null;
    const view = document.createElement("div");
    view.className = "maintenance-view";
    function showType(type) {
        const selection = commitSelection(history, type);
        const pairs = joint && selection.count ? jointEditList(joint, type, repo, byPath) : null;
        view.replaceChildren(...maintenanceView(selection, pairs));
    }

    const panel = document.createElement("div");
    if (types.length > 1) panel.appendChild(typeFilter(types, byFile.length, showType));
    panel.appendChild(view);
    showType(null);
    return panel;
}

// "All files 13 · Context 9 · Skill 4": one button per type, in the same order as the
// type tiles. Pairs can include a partner of another type.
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
/** @param {ReturnType<typeof commitSelection>} selection */
function maintenanceView({ type, count, files, changes, series }, pairs) {
    // The chart is drawn in the type's color, or the usual teal for all files.
    const scope = type === null ? { subject: "agent configuration files", all: "all files", color: "var(--chart-bar)" }
                                : { subject: type + " files", all: "all " + type + " files", color: typeColor(type) };
    if (count === 0) {
        return [note("No commits found for the " + plural(files.length, type === null ? "file" : type + " file") + ".")];
    }

    const summary = note(plural(count, "commit") + " changed " + scope.subject + " (" +
                         plural(changes, "file change") + ").");

    let selected = null;   // path of the file shown in the chart, null for all files in view
    const select = (path) => {
        selected = path === selected ? null : path;
        chart.setFile(selected);
        grid.setFile(selected);
        table.setFile(selected);
        pairs?.setFile(selected);
    };
    const chart = commitChart(series, scope, () => select(null));
    const grid = activityGrid(series, files, select, /*showTypes=*/type === null);
    const table = periodTable(series, scope);

    const elements = [summary, chart.element, grid.element, table.element];
    if (pairs) elements.splice(1, 0, pairs.element);
    return elements;
}
