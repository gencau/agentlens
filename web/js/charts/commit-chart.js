import { UNIT_NAMES, periodLabel, tickLabel } from "../shared/dates.js";
import { element, svgElement, textButton } from "../shared/dom.js";
import { NUMBER, capitalize, plural } from "../shared/formatting.js";
import { TABLE_ROWS, cell, scrollAfterRows, statRow, statsTable } from "../shared/tables.js";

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
export function commitChart({ unit, periods }, scope, onShowAll) {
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
            const showAll = textButton("Show " + scope.all, onShowAll);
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

// The chart's numbers, newest first, inside a closed <details>. With a file selected
// (setFile), the columns are that file's commits and the commits of all files in scope.
export function periodTable({ unit, periods }, scope) {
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
