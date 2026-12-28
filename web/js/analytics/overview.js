import { depthChart, sizeChart } from "../charts/distribution.js";
import { element, note } from "../shared/dom.js";
import { NUMBER, isCount, isObject, plural } from "../shared/formatting.js";
import { cell, countCell, meter, sizeCell, statRow, statsTable } from "../shared/tables.js";
import { typeColor, typeSwatch } from "../shared/types.js";

// Reads data.analytics, as written by handleAnalyze (agentlens_server/handlers/repo_handlers.cpp)
// with the to_json functions in agentlens_core/analytics/structure.cpp:
//   size              { total_size, min_size, max_size, mean_size, median_size }   (bytes)
//   location          { top_level, nested, max_depth }
//   size_by_type      { "<Type>": <size object>, ... }
//   location_by_type  { "<Type>": <location object>, ... }
// Only the keys above are read, so extra keys in these objects are ignored.
// The distribution charts are drawn from data.files (each file's size and path).

export function overviewPanel(analytics, files, groups) {
    const fileCount = files.length;
    const grid = document.createElement("div");
    grid.className = "analytics-grid";
    const caption = "Across " + plural(fileCount, "file");
    grid.append(
        analyticsSection("Size", sizeContent(analytics.size, files, caption)),
        analyticsSection("By type", typeContent(analytics, fileCount, groups)),
        analyticsSection("Location", locationContent(analytics.location, files, caption)));
    return grid;
}

// Per-type stats for one tile; undefined parts show a note instead of a table.
export function typeAnalytics(analytics, type) {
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
export function sizeContent(size, files, caption) {
    if (!isObject(size)) return note("The server did not send size analytics.");
    if (files.length === 0) return note("No agent configuration files to measure.");

    const table = statsTable(["Metric", "Size"], caption);
    for (const [label, key] of SIZE_ROWS) {
        table.tBodies[0].appendChild(statRow(label, sizeCell(size[key])));
    }
    table.createTFoot().appendChild(statRow("Total", sizeCell(size.total_size)));
    return withChart(sizeChart(files), table);
}

export function locationContent(location, files, caption) {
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
