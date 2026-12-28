import { locationContent, sizeContent } from "./analytics/overview.js";
import { element, icon, pathLink } from "./shared/dom.js";
import { typeColor, typeSwatch } from "./shared/types.js";

// A tile shows either its file list or, after clicking the analytics button in its
// header, the size and location stats for its type. Both scroll inside the tile.
export function buildTile(type, typeFiles, stats) {
    const tile = document.createElement("article");
    tile.className = "tile";
    tile.style.setProperty("--type-color", typeColor(type));   // top border and charts

    const list = document.createElement("ul");
    list.className = "tile-body";
    for (const file of typeFiles) {
        const item = document.createElement("li");
        item.appendChild(pathLink(file));
        list.appendChild(item);
    }

    // Size and Location side by side when the tile is wide enough, stacked otherwise.
    const statsGrid = document.createElement("div");
    statsGrid.className = "tile-stats-grid";
    for (const [title, content] of [["Size", sizeContent(stats.size, typeFiles)],
                                    ["Location", locationContent(stats.location, typeFiles)]]) {
        const group = document.createElement("section");
        group.append(element("h4", title), content);
        statsGrid.appendChild(group);
    }
    const panel = document.createElement("div");
    panel.className = "tile-body tile-stats";
    panel.hidden = true;
    panel.appendChild(statsGrid);

    const toggle = document.createElement("button");
    toggle.type = "button";
    toggle.className = "icon-button";
    toggle.setAttribute("aria-label", type + " analytics");
    toggle.setAttribute("aria-pressed", "false");
    toggle.title = "Show analytics";
    toggle.appendChild(icon("icon-analytics"));

    const actions = document.createElement("div");
    actions.className = "tile-actions";
    actions.append(element("span", String(typeFiles.length), "count"), toggle);

    const header = document.createElement("header");
    header.className = "tile-header";
    const title = document.createElement("h3");
    title.append(typeSwatch(type), type);
    header.append(title, actions);
    tile.append(header, list, panel);

    // Scroll cues: a line under the header once scrolled, a fade while more is below.
    const visibleBody = () => (panel.hidden ? list : panel);
    const updateScrollCues = () => {
        const body = visibleBody();
        tile.classList.toggle("scrolled", body.scrollTop > 0);
        tile.classList.toggle("has-more", body.scrollTop + body.clientHeight < body.scrollHeight - 1);
    };
    for (const body of [list, panel]) {
        body.addEventListener("scroll", updateScrollCues, { passive: true });
    }

    toggle.addEventListener("click", () => {
        const showStats = panel.hidden;
        panel.hidden = !showStats;
        list.hidden = showStats;
        toggle.setAttribute("aria-pressed", String(showStats));
        toggle.title = showStats ? "Show files" : "Show analytics";
        updateScrollCues();
    });

    requestAnimationFrame(updateScrollCues);   // after layout, once sizes are known
    return tile;
}
