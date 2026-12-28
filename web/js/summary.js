import { element, icon, pathLink, safeLink } from "./shared/dom.js";
import { plural } from "./shared/formatting.js";
import { scrollAfterRows } from "./shared/tables.js";
import { agentFiles, groupByType } from "./shared/files.js";
import { typeSwatch } from "./shared/types.js";

export function buildSummary(data, files, toggles) {
    const summary = document.createElement("div");
    summary.className = "summary";

    const title = document.createElement("h2");
    title.appendChild(safeLink("https://github.com/" + data.repository, data.repository));
    summary.appendChild(title);

    const typeCount = new Set(files.map((f) => f.type)).size;
    const chips = document.createElement("div");
    chips.className = "chips";
    chips.append(
        element("span", "branch: " + (data.branch || "?"), "chip"),
        element("span", plural(files.length, "file"), "chip accent"),
        element("span", plural(typeCount, "type"), "chip"));
    summary.appendChild(chips);

    // Toggles for the cards below the summary, at the right end of the row.
    const actions = document.createElement("div");
    actions.className = "summary-actions";
    actions.append(...toggles);
    summary.appendChild(actions);

    // The agents get a line of their own under the name, then the list a chip opens.
    const agents = agentChips(files);
    if (agents) summary.append(agents.rows, agents.panel);
    return summary;
}

// Each chip opens a list of the files that agent loads.
function agentChips(files) {
    const { agents, standard } = agentFiles(files);
    if (agents.length === 0 && standard.length === 0) return null;

    const panel = document.createElement("section");
    panel.className = "agent-files";
    panel.id = "agent-files";
    panel.hidden = true;

    // The pressed chip, if any. Only one list is open at a time.
    let pressed = null;
    function toggle(chip, title, sections) {
        if (pressed) pressed.setAttribute("aria-pressed", "false");
        if (pressed === chip) {
            pressed = null;
            panel.hidden = true;
            panel.replaceChildren();
            return;
        }
        pressed = chip;
        chip.setAttribute("aria-pressed", "true");
        panel.replaceChildren(...agentFileList(title, sections, () => {
            toggle(chip);      // pressing the open chip again closes the list
            chip.focus();
        }));
        panel.hidden = false;
    }

    const rows = document.createElement("div");
    rows.className = "agent-rows";
    const row = agentRow();
    rows.appendChild(row);

    if (agents.length === 0) {
        row.append(agentChip("Shared format", standard.length, null, null,
                       plural(standard.length, "file") + " in a shared format read by several agents " +
                       "(AGENTS.md, .agents/skills, .mcp.json, ...)",
                       (chip) => toggle(chip, "Shared format", [{ heading: "", files: standard }])),
                   element("span", "No agent-specific files", "agent-note"));
        return { rows, panel };
    }

    for (const { agent, ownFiles, sharedFiles, loads } of agents) {
        row.appendChild(agentChip(agent, loads, ownFiles.length, sharedFiles.length,
            agent + " loads " + plural(loads, "file") + ": " + ownFiles.length + " in its own format, " +
            sharedFiles.length + " written for other agents or in a shared format",
            (chip) => toggle(chip, "Loaded by " + agent, [
                { heading: "Own format", files: ownFiles },
                { heading: "Shared", files: sharedFiles },
            ])));
    }
    return { rows, panel };
}

// The agents line, starting with its label: the agent icon and "Agents".
function agentRow() {
    const row = document.createElement("div");
    row.className = "chips agent-chips";
    const label = document.createElement("span");
    label.className = "agents-label";
    label.append(icon("icon-agent"), "Agents");
    row.appendChild(label);
    return row;
}

// "Cursor  13 files  1 own · 12 shared", with a bar under it: own files (dark) against
// shared ones (light). own and shared are null for "Shared format", which has neither.
function agentChip(label, total, own, shared, title, onClick) {
    const chip = document.createElement("button");
    chip.type = "button";
    chip.className = "agent-chip";
    chip.title = title + ". Show them";
    chip.setAttribute("aria-pressed", "false");
    chip.setAttribute("aria-controls", "agent-files");

    const line = document.createElement("span");
    line.className = "agent-chip-line";
    line.append(element("span", label, "agent-chip-name"),
                element("span", plural(total, "file"), "agent-chip-count"));
    if (shared > 0) line.appendChild(element("span", own + " own · " + shared + " shared", "agent-chip-detail"));
    chip.appendChild(line);

    if (own !== null) chip.appendChild(ownSharedBar(own, shared));
    chip.addEventListener("click", () => onClick(chip));
    return chip;
}

// Two segments as long as their counts. The chip's text already gives the numbers,
// so screen readers skip it.
function ownSharedBar(own, shared) {
    const bar = document.createElement("span");
    bar.className = "agent-bar";
    bar.setAttribute("aria-hidden", "true");
    for (const [count, kind] of [[own, "own"], [shared, "shared"]]) {
        if (count === 0) continue;
        const segment = document.createElement("span");
        segment.className = "agent-bar-" + kind;
        segment.style.flexGrow = String(count);
        bar.appendChild(segment);
    }
    return bar;
}

// The panel's content: a heading with a close button, then each section ("Own format",
// "Shared") with its files by type. A shared file also says whose format it is
// ("Context · Claude"). Empty sections are left out. Long lists scroll after 8 rows.
function agentFileList(title, sections, onClose) {
    const header = document.createElement("div");
    header.className = "agent-files-header";
    const close = document.createElement("button");
    close.type = "button";
    close.className = "icon-button";
    close.setAttribute("aria-label", "Close the list");
    close.title = "Close";
    close.appendChild(icon("icon-close"));
    close.addEventListener("click", onClose);
    let total = 0;
    for (const section of sections) total += section.files.length;
    header.append(element("h3", title + " · " + plural(total, "file")), close);

    const list = document.createElement("ul");
    list.className = "agent-file-list";
    const items = [];
    for (const section of sections) {
        if (section.files.length === 0) continue;
        if (section.heading) {
            const heading = element("li", section.heading + " · " + section.files.length, "agent-file-group");
            list.appendChild(heading);
            items.push(heading);
        }
        for (const [type, typeFiles] of groupByType(section.files)) {
            for (const file of typeFiles) {
                const item = document.createElement("li");
                item.append(typeSwatch(type), pathLink(file), element("span", type + ownerOf(file, section), "agent-file-type"));
                list.appendChild(item);
                items.push(item);
            }
        }
    }
    return [header, scrollAfterRows(list, items, 8)];
}

// " · Claude" or " · shared format" for a shared file; nothing in other sections.
function ownerOf(file, section) {
    if (section.heading !== "Shared") return "";
    const forAgents = Array.isArray(file.written_for) ? file.written_for : [];
    return " · " + (forAgents.length > 0 ? forAgents.join(", ") : "shared format");
}
