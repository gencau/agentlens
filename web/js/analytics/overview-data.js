import { groupByType } from "../shared/files.js";
import { isCount, isObject, plural } from "../shared/formatting.js";

// Reads data.analytics, as written by handleAnalyze (agentlens_server/handlers/repo_handlers.cpp)
// with the to_json functions in agentlens_core/analytics/structure.cpp:
//   size              { total_size, min_size, max_size, mean_size, median_size }   (bytes)
//   location          { top_level, nested, max_depth }
//   size_by_type      { "<Type>": <size object>, ... }
//   location_by_type  { "<Type>": <location object>, ... }
// Only the keys above are read, so extra keys in these objects are ignored.
// The distribution charts are drawn from data.files (each file's size and path).

export function overviewData(analytics, files) {
    const source = isObject(analytics) ? analytics : {};
    const tiles = groupByType(files).map(([type, list]) => ({
        type, files: list, stats: fileStats(source.size_by_type?.[type], source.location_by_type?.[type], list),
    }));
    const byCount = tiles.map(({ type, files, stats }) => ({
        type, count: files.length, bytes: stats.size?.total_size,
    })).sort((a, b) => b.count - a.count);
    return { ...fileStats(source.size, source.location, files), tiles, byCount };
}

function fileStats(size, location, files) {
    const stats = { count: files.length };
    if (isObject(size)) {
        stats.size = size;
        stats.sizeBins = sizeDistribution(files);
    }
    if (isObject(location)) {
        const { top_level: top, nested, max_depth: depth } = location;
        const total = isCount(top) && isCount(nested) ? top + nested : files.length;
        stats.location = { top, nested, depth, total };
        stats.depthBins = depthDistribution(files);
    }
    return stats;
}

const MAX_BINS = 8;

// File counts in power-of-two size ranges.
function sizeDistribution(files) {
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

    const counts = Array(Math.ceil((hi - lo + 1) / step)).fill(0);
    for (const exponent of exponents) counts[Math.floor((exponent - lo) / step)]++;
    const bins = [];
    const edges = [];
    for (const [index, count] of counts.entries()) {
        const e = lo + index * step;
        const from = e === lo && sizes.includes(0) ? 0 : 2 ** e;
        const to = 2 ** (e + step);
        edges.push(edgeLabel(from));
        bins.push({ count, title: edgeLabel(from) + " – " + edgeLabel(to) + ": " + share(count, sizes.length) });
    }
    edges.push(edgeLabel(2 ** (lo + bins.length * step)));
    return { bins, edges };
}

// Files per number of folders between the repository root and the file.
function depthDistribution(files) {
    if (files.length < 2) return null;
    const depths = files.map((f) => (String(f.path || "").match(/\//g) || []).length);
    const deepest = depths.reduce((a, b) => Math.max(a, b), 2);   // at least 0, 1, 2
    const last = Math.min(deepest, MAX_BINS - 1);                // deeper files share the last column

    const counts = Array(last + 1).fill(0);
    for (const depth of depths) counts[Math.min(depth, last)]++;
    const bins = [];
    for (const [d, count] of counts.entries()) {
        const folded = d === last && deepest > last;
        const where = d === 0 ? "Top level"
            : folded ? d + " or more folders deep"
            : plural(d, "folder") + " deep";
        bins.push({ count, tick: folded ? d + "+" : String(d), title: where + ": " + share(count, files.length) });
    }
    return { bins };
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
