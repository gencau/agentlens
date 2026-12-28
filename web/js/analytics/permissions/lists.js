import { element, textButton } from "../../shared/dom.js";

// Rows of a list shown before its "Show all" button.
export const PERMISSION_ROWS = 10;

// Up to PERMISSION_ROWS rows, then a "Show all" button that adds the others.
export function limitedList(items, buildRow, limit = PERMISSION_ROWS) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const item of items.slice(0, limit)) list.appendChild(buildRow(item));
    if (items.length <= limit) return list;

    const more = textButton("Show all " + items.length, () => {
        for (const item of items.slice(limit)) list.appendChild(buildRow(item));
        more.remove();
    });
    more.classList.add("permission-more");
    const wrap = document.createElement("div");
    wrap.append(list, more);
    return wrap;
}

// "Claude · Copilot", in the accent color.
export function agentList(agents) {
    return element("span", agents.join(" · "), "permission-agents");
}
