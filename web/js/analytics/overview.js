import { columnChart } from "../charts/distribution.js";
import { element, note } from "../shared/dom.js";
import { NUMBER, isCount, plural } from "../shared/formatting.js";
import { cell, countCell, meter, sizeCell, statRow, statsTable } from "../shared/tables.js";
import { typeColor, typeSwatch } from "../shared/types.js";

export function overviewPanel(overview) {
    const grid = document.createElement("div");
    grid.className = "analytics-grid";
    const caption = "Across " + plural(overview.count, "file");
    grid.append(
        analyticsSection("Size", sizeContent(overview, caption)),
        analyticsSection("By type", typeContent(overview)),
        analyticsSection("Location", locationContent(overview, caption)));
    return grid;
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
export function sizeContent({ size, sizeBins, count }, caption) {
    if (!size) return note("The server did not send size analytics.");
    if (count === 0) return note("No agent configuration files to measure.");

    const table = statsTable(["Metric", "Size"], caption);
    for (const [label, key] of SIZE_ROWS) {
        table.tBodies[0].appendChild(statRow(label, sizeCell(size[key])));
    }
    table.createTFoot().appendChild(statRow("Total", sizeCell(size.total_size)));
    return withChart(columnChart(sizeBins, "Files by size", "File size"), table);
}

export function locationContent({ location, depthBins, count }, caption) {
    if (!location) return note("The server did not send location analytics.");
    if (count === 0) return note("No agent configuration files to locate.");

    const { top, nested, depth, total } = location;
    const table = statsTable(["Where", "Files"], caption);
    table.tBodies[0].append(
        statRow("Top level", countCell(top, total)),
        statRow("In folders", countCell(nested, total)));
    table.createTFoot().appendChild(statRow("Deepest folder level",
        cell(isCount(depth) ? NUMBER.format(depth) : "—",
             "Folders between the repository root and the most deeply nested file")));
    return withChart(columnChart(depthBins, "Files by folder depth", "Folder depth (0 = top level)"), table);
}

function withChart(chart, table) {
    const content = document.createDocumentFragment();
    if (chart) content.appendChild(chart);
    content.appendChild(table);
    return content;
}

// One row per type, most common first, with its share of the files and total size.
function typeContent({ byCount, count, size }) {
    if (count === 0) return note("No agent configuration files to compare.");

    const table = statsTable(["Type", "Files", "Size"], "Across " + plural(byCount.length, "type"));
    for (const row of byCount) {
        const name = document.createDocumentFragment();
        name.append(typeSwatch(row.type), row.type, meter(row.count / count, typeColor(row.type)));
        table.tBodies[0].appendChild(statRow(name, countCell(row.count, count), sizeCell(row.bytes)));
    }
    table.createTFoot().appendChild(statRow("Total", countCell(count), sizeCell(size?.total_size)));
    return table;
}
