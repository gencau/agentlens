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
    return { broken, others, partialTree: data.tree_complete === false, incomplete: data.complete === false };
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
