import { element } from "../shared/dom.js";
import { NUMBER, isCount, plural } from "../shared/formatting.js";

const MAX_BINS = 8;

// Files per size range. Each range is twice as wide as the one before (1–2 KB,
// 2–4 KB, ...) because config files span orders of magnitude: with equal widths
// nearly every file would land in the first range.
export function sizeChart(files) {
    // Symlinks are left out, as in the server's size statistics: their size is a path's length.
    const sizes = files.filter((f) => f.symlink !== true).map((f) => f.size).filter(isCount);
    if (sizes.length < 2) return null;

    const exponents = sizes.map(log2Floor);           // file in [2^e, 2^(e+1)) bytes
    let lo = exponents.reduce((a, b) => Math.min(a, b));
    let hi = exponents.reduce((a, b) => Math.max(a, b));
    if (hi - lo < 2) {                                // at least 3 ranges, data in the middle
        lo = Math.max(0, lo - 1);
        hi = Math.max(hi, lo + 2);
    }
    // Ranges of x4, x8, ... when doubling would need more than MAX_BINS columns.
    const step = Math.ceil((hi - lo + 1) / MAX_BINS);

    const bins = [];
    const edges = [];
    for (let e = lo; e <= hi; e += step) {
        const from = e === lo && sizes.includes(0) ? 0 : 2 ** e;
        const to = 2 ** (e + step);
        const count = exponents.filter((x) => x >= e && x < e + step).length;
        edges.push(edgeLabel(from));
        bins.push({ count, title: edgeLabel(from) + " – " + edgeLabel(to) + ": " + share(count, sizes.length) });
    }
    edges.push(edgeLabel(2 ** (lo + bins.length * step)));
    return columnChart(bins, { name: "Files by size", caption: "File size", edges });
}

// Files per number of folders between the repository root and the file.
export function depthChart(files) {
    if (files.length < 2) return null;
    const depths = files.map((f) => (String(f.path || "").match(/\//g) || []).length);
    const deepest = depths.reduce((a, b) => Math.max(a, b), 2);   // at least 0, 1, 2
    const last = Math.min(deepest, MAX_BINS - 1);                // deeper files share the last column

    const bins = [];
    for (let d = 0; d <= last; d++) {
        const folded = d === last && deepest > last;
        const count = depths.filter((x) => (folded ? x >= d : x === d)).length;
        const where = d === 0 ? "Top level"
            : folded ? d + " or more folders deep"
            : plural(d, "folder") + " deep";
        bins.push({ count, tick: folded ? d + "+" : String(d), title: where + ": " + share(count, files.length) });
    }
    return columnChart(bins, { name: "Files by folder depth", caption: "Folder depth (0 = top level)" });
}

// A small column chart: one column per bin with its count on top and the details
// as a tooltip. With edges (n + 1 labels) the ticks mark the boundaries between
// columns, as in a histogram of ranges; otherwise each column is labeled under it.
function columnChart(bins, { name, caption, edges }) {
    const figure = document.createElement("figure");
    figure.className = "chart";
    figure.setAttribute("role", "img");
    figure.setAttribute("aria-label", name + ". " + bins.map((b) => b.title).join("; "));
    figure.style.setProperty("--bins", bins.length);

    const plot = document.createElement("div");
    plot.className = "chart-plot";
    const axis = document.createElement("div");
    axis.className = "chart-axis";

    const max = bins.reduce((m, b) => Math.max(m, b.count), 1);
    const every = bins.length > 5 ? 2 : 1;   // narrow columns: label every other edge
    bins.forEach((bin, i) => {
        const column = document.createElement("div");
        column.className = "chart-col";
        column.title = bin.title;
        if (bin.count > 0) {
            const bar = element("span", "", "chart-bar");
            bar.style.height = (100 * bin.count) / max + "%";
            column.append(element("span", NUMBER.format(bin.count), "chart-value"), bar);
        }
        plot.appendChild(column);

        const slot = document.createElement("div");
        if (!edges) {
            slot.appendChild(element("span", bin.tick, "chart-tick"));
        } else {
            if (i % every === 0) slot.appendChild(element("span", edges[i], "chart-tick start"));
            if (i === bins.length - 1 && bins.length % every === 0) {
                slot.appendChild(element("span", edges[i + 1], "chart-tick end"));
            }
        }
        axis.appendChild(slot);
    });

    figure.append(plot, axis, element("figcaption", caption, "chart-caption"));
    return figure;
}

// "5 files (24%)"
function share(count, total) {
    return plural(count, "file") + " (" + Math.round((100 * count) / total) + "%)";
}

// Largest e with 2^e <= bytes (0 for 0 and 1). Exact, unlike Math.log2 near powers of two.
function log2Floor(bytes) {
    let e = 0;
    while (2 ** (e + 1) <= bytes) e++;
    return e;
}

// Range edges are powers of two, so they print as whole numbers: "512 B", "4 KB", "1 MB".
function edgeLabel(bytes) {
    const units = ["B", "KB", "MB", "GB", "TB"];
    let unit = 0;
    while (bytes >= 1024 && unit < units.length - 1) {
        bytes /= 1024;
        unit++;
    }
    return bytes + " " + units[unit];
}
