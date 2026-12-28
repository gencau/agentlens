import { FULL_DATE, periodLabel, tickLabel } from "../shared/dates.js";
import { element } from "../shared/dom.js";
import { NUMBER, plural } from "../shared/formatting.js";
import { scrollAfterRows } from "../shared/tables.js";
import { typeSwatch } from "../shared/types.js";

const GRID_ROWS = 5;         // files shown before the grid scrolls
const ACTIVITY_LEVELS = 4;   // shades of teal for 1 or more commits

// One row per file: its path, one square per period (darker for more commits, like a
// contribution calendar) and its total commits, "12+" when it has more commits than
// were fetched. Each row is a button that shows its file in the chart. The shades only
// repeat numbers the chart and its table give, so color is never the only way to read
// them. With showTypes, each file name starts with its type's dot (and the type is in
// the row's tooltip). Returns { element, setFile }.
export function activityGrid({ unit, periods }, files, onSelect, showTypes) {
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
