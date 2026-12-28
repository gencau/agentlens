import { isObject } from "../shared/formatting.js";

// Classify each reference once, then rank files by missing and total broken references.
export function referenceData(data) {
    const broken = [];
    const others = [];
    for (const file of Array.isArray(data.files) ? data.files : []) {
        if (!isObject(file) || typeof file.path !== "string") continue;
        const entry = classify(file);
        if (entry.problems.length) broken.push(entry);
        else others.push(entry);
    }
    broken.sort((a, b) => b.missing - a.missing || b.problems.length - a.problems.length ||
                          a.file.path.localeCompare(b.file.path));
    others.sort((a, b) => a.file.path.localeCompare(b.file.path));
    return { broken, others, byCommit: sharedBreakages(broken),
             partialTree: data.tree_complete === false, incomplete: data.complete === false };
}

// Group current references to paths deleted or renamed in the same commit.
function sharedBreakages(broken) {
    const commits = new Map();
    for (const { file, problems } of broken) {
        for (const ref of problems) {
            if (ref.status !== "moved" && ref.status !== "missing") continue;
            const sha = ref.broken?.sha;
            if (typeof sha !== "string" || !sha.trim()) continue;
            if (!commits.has(sha)) commits.set(sha, { sha, date: ref.broken.date, files: new Set(), references: [] });
            const group = commits.get(sha);
            group.files.add(file.path);
            group.references.push({ file, ref });
        }
    }
    return [...commits.values()].filter((group) => group.references.length > 1)
        .sort((a, b) => b.files.size - a.files.size || b.references.length - a.references.length ||
                        a.sha.localeCompare(b.sha));
}

function classify(file) {
    const entry = { file, problems: [], found: [], unknown: [], missing: 0, moved: 0, noMatch: 0, count: 0 };
    for (const ref of Array.isArray(file.references) ? file.references : []) {
        if (!isObject(ref) || typeof ref.text !== "string") continue;
        entry.count++;
        if (ref.status === "found") entry.found.push(ref);
        else if (ref.status === "unknown") entry.unknown.push(ref);
        else {
            if (ref.status === "missing") entry.missing++;
            else if (ref.status === "moved") entry.moved++;
            else if (ref.status === "no_match") entry.noMatch++;
            else continue;
            entry.problems.push(ref);
        }
    }
    return entry;
}
