/**
 * @template {keyof HTMLElementTagNameMap} Tag
 * @param {Tag} tag
 * @param {string | null} [text]
 * @param {string} [className]
 */
export function element(tag, text, className) {
    const el = document.createElement(tag);
    el.textContent = text;
    if (className) el.className = className;
    return el;
}

export function textButton(label, onClick) {
    const button = element("button", label, "text-button");
    button.type = "button";
    button.addEventListener("click", onClick);
    return button;
}

// An SVG element with the given attributes, and its text set with textContent.
export function svgElement(tag, attributes, text) {
    const el = document.createElementNS("http://www.w3.org/2000/svg", tag);
    for (const [name, value] of Object.entries(attributes)) el.setAttribute(name, value);
    if (text !== undefined) el.textContent = text;
    return el;
}

// An icon from the sprite at the top of index.html. Decorative: the text next to it says what it is.
export function icon(id) {
    const SVG_NS = "http://www.w3.org/2000/svg";
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("class", "icon");
    svg.setAttribute("aria-hidden", "true");
    const use = document.createElementNS(SVG_NS, "use");
    use.setAttribute("href", "#" + id);
    svg.appendChild(use);
    return svg;
}

// Small status icons: an equals sign or a check in a circle, a warning triangle, an
// exclamation in a circle, a link.
// The shape tells them apart too, so the color is never the only cue.
export function statusIcon(kind) {
    const svg = svgElement("svg", { class: "status-icon " + kind, viewBox: "0 0 16 16", "aria-hidden": "true" });
    if (kind === "identical") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M4.8 6.4h6.4M4.8 9.6h6.4", class: "status-mark" }));
    } else if (kind === "good") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M4.8 8.2l2.1 2.1 4.3-4.6", class: "status-mark" }));
    } else if (kind === "warning") {
        svg.append(svgElement("path", { d: "M8 1.5l7 12.5H1z", class: "status-fill" }),
                   svgElement("path", { d: "M8 6v3.6M8 11.6v.1", class: "status-mark" }));
    } else if (kind === "serious") {
        svg.append(svgElement("circle", { cx: 8, cy: 8, r: 7, class: "status-fill" }),
                   svgElement("path", { d: "M8 4.4v4.4M8 11.3v.1", class: "status-mark" }));
    } else {
        svg.append(svgElement("path", { d: "M6.6 9.4l2.8-2.8M7.4 4.6l1.1-1.1a2.6 2.6 0 013.7 3.7l-1.1 1.1M8.6 11.4l-1.1 1.1a2.6 2.6 0 01-3.7-3.7l1.1-1.1",
                                        class: "status-line" }));
    }
    return svg;
}

/** @returns {HTMLElement} */
export function note(text) {
    return element("p", text, "analytics-note");
}

// Segments longer than this may break inside, so they can never overflow the tile.
const LONG_SEGMENT = 32;

// Shows the folders muted and the file name bold, linked to the file on GitHub.
// Each segment ("dir/", "file.md") is kept on one line and a <wbr> after every "/"
// lets long paths wrap only between segments.
export function pathLink(file) {
    const path = file.path || "";
    const parts = path.split("/");
    const link = safeLink(file.link, null, "path");
    link.title = path;

    parts.forEach((part, i) => {
        const isFile = i === parts.length - 1;
        const text = isFile ? part : part + "/";
        const classes = (isFile ? "file" : "dir") + (text.length > LONG_SEGMENT ? " seg long" : " seg");
        link.appendChild(element("span", text, classes));
        if (!isFile) link.appendChild(document.createElement("wbr"));
    });
    return link;
}

// Only GitHub URLs become links; anything else is shown as plain text.
export function safeLink(url, text, className) {
    if (typeof url !== "string" || !url.startsWith("https://github.com/")) return element("span", text, className);
    const el = element("a", text, className);
    el.href = url;
    el.target = "_blank";
    el.rel = "noopener noreferrer";
    return el;
}
