import { isCount, isObject } from "../shared/formatting.js";

// Rank each folder and glob combination by the changes since its newest edit.
export function codeEvolutionData(data) {
    const files = Array.isArray(data.files) ? data.files : [];
    const noSource = Array.isArray(data.no_source) ? data.no_source : [];
    const notCompared = Array.isArray(data.not_compared) ? data.not_compared : [];
    const known = files.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.folder === "string" &&
                                      isCount(f.code_commits));
    const hasNoSource = noSource.some((path) => typeof path === "string");
    const otherTypes = notCompared.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.type === "string");

    // scope (folder and globs) -> its files, each scope summed up by its most recently edited file.
    const byScope = new Map();
    for (const file of known) {
        const globs = Array.isArray(file.globs) ? file.globs.filter((g) => typeof g === "string") : [];
        const key = file.folder + "\n" + globs.join("\n");
        if (!byScope.has(key)) byScope.set(key, { folder: file.folder, globs, files: [] });
        byScope.get(key).files.push(file);
    }
    const groups = [...byScope.values()].map((g) => ({ ...g, newest: newestEdit(g.files) }));
    groups.sort((a, b) => b.newest.code_commits - a.newest.code_commits || a.folder.localeCompare(b.folder) ||
                          a.globs.length - b.globs.length || a.globs.join().localeCompare(b.globs.join()));

    const moved = [];
    const still = [];
    for (const group of groups) {
        group.files.sort((a, b) => a.path.localeCompare(b.path));
        if (group.newest.code_commits > 0 || group.newest.complete === false) moved.push(group);
        else still.push(group);
    }
    otherTypes.sort((a, b) => a.path.localeCompare(b.path));
    return { moved, still, otherTypes, hasNoSource };
}

// The file edited last: the folder's configuration as it stands.
function newestEdit(files) {
    return files.reduce((newest, f) => f.last_config_change > newest.last_config_change ? f : newest);
}
