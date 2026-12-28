import { isCount, isObject } from "../shared/formatting.js";

// Rank each scope by the largest observed count for any of its files.
export function codeEvolutionData(data) {
    const files = Array.isArray(data.files) ? data.files : [];
    const noSource = Array.isArray(data.no_source) ? data.no_source : [];
    const notCompared = Array.isArray(data.not_compared) ? data.not_compared : [];
    const known = files.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.folder === "string" &&
                                      isCount(f.code_commits));
    const hasNoSource = noSource.some((path) => typeof path === "string");
    const otherTypes = notCompared.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.type === "string");

    // Group only configurations with the same folder and globs.
    const byScope = new Map();
    for (const file of known) {
        const globs = Array.isArray(file.globs) ? file.globs.filter((g) => typeof g === "string") : [];
        const key = file.folder + "\n" + globs.join("\n");
        if (!byScope.has(key)) byScope.set(key, { folder: file.folder, globs, files: [] });
        byScope.get(key).files.push(file);
    }
    const groups = [...byScope.values()].map(describeScope);
    groups.sort((a, b) => b.most.code_commits - a.most.code_commits || a.folder.localeCompare(b.folder) ||
                          a.globs.length - b.globs.length || a.globs.join().localeCompare(b.globs.join()));

    const moved = [];
    const still = [];
    for (const group of groups) {
        if (group.most.code_commits > 0 || group.pending || group.cutOff) moved.push(group);
        else still.push(group);
    }
    otherTypes.sort((a, b) => a.path.localeCompare(b.path));
    return { moved, still, otherTypes, hasNoSource };
}

function describeScope(group) {
    const { files } = group;
    files.sort((a, b) => b.code_commits - a.code_commits || a.path.localeCompare(b.path));
    const newest = files.reduce((last, f) => f.last_config_change > last.last_config_change ? f : last);
    const most = files[0].code_commits > newest.code_commits ? files[0] : newest;
    const pending = files.some((f) => f.complete === false && !f.cut_off);
    const cutOff = files.some((f) => f.cut_off === true);
    return { ...group, most, newest, pending, cutOff };
}
