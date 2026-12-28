export function isObject(value) {
    return value !== null && typeof value === "object" && !Array.isArray(value);
}

export function isCount(value) {
    return Number.isFinite(value) && value >= 0;
}

export const NUMBER = new Intl.NumberFormat();

// Steps of 1024: under 1024 bytes in whole bytes, then KB, MB, ... with one decimal.
export function formatBytes(bytes) {
    if (bytes < 1024) return bytes + " B";
    const units = ["KB", "MB", "GB", "TB"];
    let value = bytes / 1024;
    let unit = 0;
    // Check the value as it will be displayed, so e.g. 1,048,575 bytes is "1.0 MB", not "1024.0 KB".
    while (Number(value.toFixed(1)) >= 1024 && unit < units.length - 1) {
        value /= 1024;
        unit++;
    }
    return value.toFixed(1) + " " + units[unit];
}

export function capitalize(text) {
    return text.charAt(0).toUpperCase() + text.slice(1);
}

export function plural(n, word) {
    return n + " " + word + (n === 1 ? "" : "s");
}

// textContent (not innerHTML) so repo and file names are never interpreted as HTML.

// A repo path as seen from a group's folder: "packages/web/AGENTS.md" from "packages/web"
// is "AGENTS.md". Paths outside the folder stay whole.
export function fromFolder(folder, path) {
    return folder && path.startsWith(folder + "/") ? path.slice(folder.length + 1) : path;
}
