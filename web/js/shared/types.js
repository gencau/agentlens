import { element } from "./dom.js";

// Tile order follows ConfigType in agentlens_core/agent_configs/config_types.h.
// Types not listed here still get a tile, after these.
const TYPE_ORDER = ["Context", "Command", "Subagent", "Skill", "Settings", "Hook", "Rule", "MCP"];

// Each type keeps one color everywhere (tiles, analytics, the maintenance filters and
// chart), chosen by its place in TYPE_ORDER rather than by how many files it has, so
// filtering never repaints a type. The colors are --type-1 ... --type-8 in style.css;
// unlisted types and "Other" share a gray. A type's color always sits next to its name.
export function typeColor(type) {
    const i = TYPE_ORDER.indexOf(type);
    return i === -1 ? "var(--type-other)" : "var(--type-" + (i + 1) + ")";
}

// A small dot in the type's color, to put before its name. Decorative: the name says it.
export function typeSwatch(type) {
    const swatch = element("span", "", "type-swatch");
    swatch.setAttribute("aria-hidden", "true");
    swatch.style.background = typeColor(type);
    return swatch;
}

// Groups files by type in TYPE_ORDER, with paths sorted alphabetically in each group.
export function groupByType(files) {
    const groups = new Map();
    for (const file of files) {
        const type = file.type || "Other";
        if (!groups.has(type)) groups.set(type, []);
        groups.get(type).push(file);
    }
    const rank = (type) => {
        const i = TYPE_ORDER.indexOf(type);
        return i === -1 ? TYPE_ORDER.length : i;
    };
    return [...groups.entries()]
        .sort(([a], [b]) => rank(a) - rank(b) || a.localeCompare(b))
        .map(([type, list]) => [type, list.sort((x, y) => x.path.localeCompare(y.path))]);
}

// Same order as the server's Agent bits (config_types.h).
export const AGENT_ORDER = ["Claude", "Codex", "Gemini", "Copilot", "Cursor"];

// The map's entries in AGENT_ORDER, then any agent the page doesn't know, alphabetically.
export function inAgentOrder(map) {
    const known = AGENT_ORDER.filter((agent) => map.has(agent));
    const others = [...map.keys()].filter((agent) => !AGENT_ORDER.includes(agent)).sort();
    return [...known, ...others].map((agent) => [agent, map.get(agent)]);
}

// The files a tab looks at, shown the same way at the top of each tab that doesn't read
// every configuration file: "Scope", what it reads, then why the others are left out.
// types: type names ("Context", "Rule"), each shown after its color dot, or a description
// when the scope isn't a set of types ("Markdown files of every type").
export function scopeNote(types, reason) {
    const box = document.createElement("p");
    box.className = "scope-note";
    box.appendChild(element("span", "Scope", "scope-label"));
    if (typeof types === "string") {
        box.appendChild(element("span", types, "scope-type"));
    } else {
        for (const type of types) {
            const chip = element("span", "", "scope-type");
            chip.append(typeSwatch(type), type);
            box.appendChild(chip);
        }
    }
    if (reason) box.appendChild(element("span", reason, "scope-reason"));
    return box;
}
