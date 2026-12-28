import { commitPeriods } from "../shared/dates.js";
import { groupByType } from "../shared/files.js";
import { isObject } from "../shared/formatting.js";

/**
 * Count each commit once overall and once per changed file.
 * @param {Pick<import("../shared/api.js").CommitResponse, "files">} data
 * @param {ReadonlyMap<string, { type: string }>} byPath
 */
export function readCommits(data, byPath) {
    /** @type {Map<string, import("../shared/dates.js").CommitActivity & { sha: string }>} */
    const bySha = new Map();
    /** @type {{ path: string, type: string, count: number, last: Date | null, complete: boolean }[]} */
    const byFile = [];
    let from;
    let interrupted = false;
    const files = isObject(data.files) ? data.files : {};
    for (const [path, file] of Object.entries(files)) {
        if (file?.status === "interrupted") interrupted = true;
        const list = isObject(file) && Array.isArray(file.commits) ? file.commits : [];
        const seenHere = new Set();
        let count = 0;
        let last = null;
        for (const commit of list) {
            if (!isObject(commit) || typeof commit.sha !== "string" || !commit.sha || seenHere.has(commit.sha)) continue;
            const date = new Date(commit.date);
            if (Number.isNaN(date.getTime())) continue;

            seenHere.add(commit.sha);
            count++;
            if (!last || date > last) last = date;
            const seen = bySha.get(commit.sha);
            if (seen) seen.paths.push(path);
            else {
                bySha.set(commit.sha, { sha: commit.sha, date, paths: [path] });
                from = Math.min(from ?? Infinity, date.getTime());
            }
        }
        const type = byPath.get(path)?.type || "Other";
        byFile.push({ path, type, count, last, complete: isObject(file) && file.complete === true });
    }
    /** @type {[string, number][]} */
    const types = groupByType(byFile).map(([type, files]) => [type, files.length]);
    return { commits: [...bySha.values()], byFile, types, from, interrupted };
}

/**
 * Keep only changed paths in the selected type, or all paths for null.
 * @param {ReturnType<typeof readCommits>} history
 * @param {string | null} type
 */
export function commitSelection({ commits: allCommits, byFile, from }, type, now = Date.now()) {
    // Most commits first.
    const files = byFile.filter((f) => type === null || f.type === type)
        .sort((a, b) => b.count - a.count || a.path.localeCompare(b.path));
    const inView = new Set(files.map((f) => f.path));

    // Each commit, keeping only the files in view; commits that changed none of them drop out.
    /** @type {import("../shared/dates.js").CommitActivity[]} */
    const commits = [];
    for (const commit of allCommits) {
        const paths = commit.paths.filter((p) => inView.has(p));
        if (paths.length > 0) commits.push({ date: commit.date, paths });
    }

    const changes = commits.reduce((sum, c) => sum + c.paths.length, 0);
    const series = commits.length ? commitPeriods(commits, from, now) : null;
    return { type, files, changes, series, count: commits.length };
}
