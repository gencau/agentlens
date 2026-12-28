import { commitPeriods } from "../shared/dates.js";
import { groupByType } from "../shared/files.js";
import { isObject } from "../shared/formatting.js";

// commits: one entry per commit ({ date, paths }), so a commit that changed several
// files counts once. byFile: per file, its commit count and latest commit date.
export function readCommits(data, byPath) {
    const bySha = new Map();
    const byFile = [];
    let from;
    let interrupted = false;
    const files = isObject(data.files) ? data.files : {};
    for (const [path, file] of Object.entries(files)) {
        if (file?.status === "interrupted") interrupted = true;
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
            else {
                bySha.set(commit.sha, { date, paths: [path] });
                from = Math.min(from ?? Infinity, date.getTime());
            }
        }
        const type = byPath.get(path)?.type || "Other";
        byFile.push({ path, type, count, last, complete: isObject(file) && file.complete === true });
    }
    const types = groupByType(byFile).map(([type, files]) => [type, files.length]);
    return { commits: [...bySha.values()], byFile, types, from, interrupted };
}

// Keep only changed paths in the selected type. A commit can touch several files.
export function commitSelection({ commits: allCommits, byFile, from }, type, now = Date.now()) {
    // Most commits first.
    const files = byFile.filter((f) => type === null || f.type === type)
        .sort((a, b) => b.count - a.count || a.path.localeCompare(b.path));
    const inView = new Set(files.map((f) => f.path));

    // Each commit, keeping only the files in view; commits that changed none of them drop out.
    const commits = [];
    for (const commit of allCommits) {
        const paths = commit.paths.filter((p) => inView.has(p));
        if (paths.length > 0) commits.push({ date: commit.date, paths });
    }

    const changes = commits.reduce((sum, c) => sum + c.paths.length, 0);
    const series = commits.length ? commitPeriods(commits, from, now) : null;
    return { type, files, changes, series, count: commits.length };
}
