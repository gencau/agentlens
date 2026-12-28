import { element } from "./dom.js";
import { TYPE_ORDER } from "./files.js";

// Each type keeps one color everywhere (tiles, analytics, the maintenance filters and
// chart), chosen by its place in TYPE_ORDER rather than by how many files it has, so
// filtering never repaints a type. The colors are --type-1 ... --type-8 in styles/base.css;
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
