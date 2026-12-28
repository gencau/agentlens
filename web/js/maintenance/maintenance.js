import { note } from "../shared/dom.js";
import { isObject, plural } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { createCard, tabs } from "../shared/tabs.js";
import { codeEvolutionPanel } from "./code-evolution.js";
import { commitsPanel, readCommits } from "./commits.js";
import { mirrorSection } from "./mirrors.js";
import { permissionHistoryPanel } from "./permission-history.js";
import { referencesPanel } from "./references.js";

export function buildMaintenance(api, files, previous) {
    const byPath = new Map(files.map((file) => [file.path, file]));
    const card = createCard("maintenance", "Maintenance", {
        title: "Maintenance patterns", previous, onOpen: open, onClose: close,
    });
    let panels = null;

    const body = lazyPanel("", "Loading commits for " + api.repo + "…", api.getCommits, (data) => {
        const { content, items } = maintenanceContent(data, api, byPath);
        if (items) {
            panels = tabs("maintenance", items, card.state);
            content.push(panels.element);
        }
        return content;
    });
    body.panel.id = "maintenance-body";
    card.element.appendChild(body.panel);

    async function open() {
        const rendered = await body.load();
        if (rendered) panels?.load();
    }

    function close() {
        body.cancel();
        panels?.cancel();
        panels = null;
    }

    return { ...card, dispose: close };
}

// Notes about missing history, then the maintenance tabs.
function maintenanceContent(data, api, byPath) {
    const { commits, byFile } = readCommits(data);
    if (byFile.length === 0) return { content: [note("No agent configuration files to look at.")] };
    if (commits.length === 0) {
        return { content: [note("No commits found for the " + plural(byFile.length, "configuration file") + ".")] };
    }

    const content = [];
    const files = isObject(data.files) ? Object.values(data.files) : [];
    if (files.some((file) => isObject(file) && file.status === "interrupted")) {
        content.push(note("GitHub stopped answering before all the history was fetched. Reload to fetch the rest."));
    } else if (data.complete !== true) {
        content.push(note("Some files have more commits than were fetched, so older activity may be missing."));
    }

    const mirrorsPanel = document.createElement("div");
    mirrorsPanel.appendChild(mirrorSection(data.mirrors, byPath));
    const items = [
        { label: "Commits", panel: commitsPanel(commits, byFile, byPath) },
        { label: "Context file co-evolution", panel: mirrorsPanel },
        { label: "Code co-evolution", ...codeEvolutionPanel(api) },
        { label: "References", ...referencesPanel(api) },
        { label: "Permission history", ...permissionHistoryPanel(api) },
    ];
    return { content, items };
}
