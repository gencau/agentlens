import { element } from "./dom.js";
import { NUMBER, formatBytes, isCount } from "./formatting.js";

export const TABLE_ROWS = 5;   // rows shown before a table scrolls

// Wraps content in a box that shows its first `rows` rows (from rowList), plus half of
// the next one so it's clear there is more to scroll to. Measured rather than fixed,
// because long paths wrap onto several lines; re-measured when the content resizes.
export function scrollAfterRows(content, rowList, rows) {
    const box = document.createElement("div");
    box.className = "table-scroll";
    box.appendChild(content);
    if (rowList.length <= rows) return box;

    new ResizeObserver(() => {
        const last = rowList[rows - 1];
        const next = rowList[rows];
        if (last.offsetHeight === 0) return;   // inside a closed <details>: measured once opened
        box.style.maxHeight = last.offsetTop + last.offsetHeight + next.offsetHeight / 2 + "px";
    }).observe(content);
    return box;
}

// A table with column headers (all but the first right-aligned) and an empty body.
export function statsTable(headers, caption) {
    const table = document.createElement("table");
    table.className = "stats-table";
    if (caption) table.appendChild(element("caption", caption));
    const head = table.createTHead().insertRow();
    headers.forEach((text, i) => {
        const th = element("th", text, i > 0 ? "num" : "");
        th.scope = "col";
        head.appendChild(th);
    });
    table.createTBody();
    return table;
}

// label: text, or nodes built with textContent.
export function statRow(label, ...cells) {
    const row = document.createElement("tr");
    const th = document.createElement("th");
    th.append(label);
    th.scope = "row";
    row.append(th, ...cells);
    return row;
}

export function cell(content, title) {
    const td = document.createElement("td");
    td.className = "num";
    td.append(content);
    if (title) td.title = title;
    return td;
}

// "3.0 KB", with the exact byte count as a tooltip.
export function sizeCell(bytes) {
    if (!isCount(bytes)) return cell("—");
    return cell(formatBytes(bytes), NUMBER.format(bytes) + (bytes === 1 ? " byte" : " bytes"));
}

// "28" followed by a muted "97%" when a total is given.
export function countCell(count, total) {
    if (!isCount(count)) return cell("—");
    const content = document.createDocumentFragment();
    content.append(NUMBER.format(count));
    if (total > 0) content.append(element("span", Math.round((100 * count) / total) + "%", "share"));
    return cell(content);
}

// A thin bar showing a fraction (0–1). Decorative: the row prints the number.
// color, if given, fills it (a type's color) on a neutral track.
export function meter(fraction, color) {
    const track = element("span", "", color ? "meter typed" : "meter");
    track.setAttribute("aria-hidden", "true");
    const fill = element("span", "", "meter-fill");
    fill.style.width = Math.min(100, Math.max(0, 100 * fraction)) + "%";
    if (color) fill.style.background = color;
    track.appendChild(fill);
    return track;
}
