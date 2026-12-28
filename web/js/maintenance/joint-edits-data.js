// Only count repeated edits outside bulk configuration changes.
export const MAX_FILES_PER_EDIT = 10;
export const MIN_SHARED_EDITS = 2;

/** @param {ReturnType<typeof import("./commit-data.js").readCommits>} history */
export function jointEdits({ commits, byFile }) {
    const files = new Map(byFile.map((file) => [file.path, file]));
    const edits = new Map();
    let bulk = 0;
    for (const commit of commits) {
        if (commit.paths.length > MAX_FILES_PER_EDIT) {
            bulk++;
            continue;
        }
        for (const path of commit.paths) {
            if (!edits.has(path)) edits.set(path, []);
            edits.get(path).push(commit);
        }
    }

    // Count one file's partners at a time. Only the first path in each pair emits a row.
    const pairs = [];
    for (const [path, list] of edits) {
        if (list.length < MIN_SHARED_EDITS) continue;
        const partners = new Map();
        for (const commit of list) {
            for (const other of commit.paths) {
                if (other <= path) continue;
                if (!partners.has(other)) partners.set(other, { count: 0, last: commit });
                const pair = partners.get(other);
                pair.count++;
                if (commit.date > pair.last.date) pair.last = commit;
            }
        }
        for (const [other, { count, last }] of partners) {
            if (count < MIN_SHARED_EDITS) continue;
            const first = fileEdits(files.get(path), list, last.date);
            const second = fileEdits(files.get(other), edits.get(other), last.date);
            pairs.push({ first, second, count, last });
        }
    }
    pairs.sort((a, b) => b.count - a.count ||
        (a.first.total + a.second.total) - (b.first.total + b.second.total) ||
        a.first.path.localeCompare(b.first.path) || a.second.path.localeCompare(b.second.path));
    return { pairs, bulk };
}

function fileEdits({ path, type, complete }, commits, last) {
    let since = 0;
    for (const commit of commits) if (commit.date > last) since++;
    return { path, type, complete, total: commits.length, since };
}

// A type or file selection keeps partners of other types visible.
export function pairsForSelection(pairs, type, path) {
    if (path !== null) return pairs.filter((p) => p.first.path === path || p.second.path === path);
    if (type !== null) return pairs.filter((p) => p.first.type === type || p.second.type === type);
    return pairs;
}

// Keep mixed pairs with the repository configuration they touch.
export function groupPairs(pairs) {
    const repository = [];
    const plugins = [];
    for (const pair of pairs) {
        if (pair.first.type === "Plugin" && pair.second.type === "Plugin") plugins.push(pair);
        else repository.push(pair);
    }
    return { repository, plugins };
}
