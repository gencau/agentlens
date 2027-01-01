import { note } from "../shared/dom.js";
import { plural } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { createCard, tabs } from "../shared/tabs.js";
import { codeEvolutionPanel } from "./code-evolution.js";
import { readCommits } from "./commit-data.js";
import { commitsPanel } from "./commits.js";
import { jointEditsPanel } from "./joint-edits.js";
import { mirrorSection } from "./mirrors.js";
import { permissionHistoryPanel } from "./permission-history.js";
import { referencesPanel } from "./references.js";

/** @param {ReturnType<typeof import("../shared/api.js").analysisApi>} api */
export function buildMaintenance(api, files, previous) {
    const byPath = new Map(files.map((file) => [file.path, file]));
    const card = createCard("maintenance", "Maintenance", {
        title: "Maintenance patterns", previous, onOpen: open, onClose: close,
    });
    let panels = null;
    const views = { configuration: { tab: 0 }, references: { tab: 0 } };

    const body = lazyPanel("", "Loading commits for " + api.repo + "…", api.getCommits, (data) => {
        const { content, items } = maintenanceContent(data, api, byPath, views);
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
/** @param {import("../shared/api.js").CommitResponse} data */
function maintenanceContent(data, api, byPath, views) {
    const history = readCommits(data, byPath);
    const { commits, byFile } = history;
    if (byFile.length === 0) return { content: [note("No agent configuration files to look at.")] };
    if (commits.length === 0) {
        return { content: [note("No commits found for the " + plural(byFile.length, "configuration file") + ".")] };
    }

    const content = [];
    if (history.interrupted) {
        content.push(note("GitHub stopped answering before all the history was fetched. Reload to fetch the rest."));
    } else if (data.complete !== true) {
        content.push(note("Some files have more commits than were fetched, so older activity may be missing."));
    }

    const label = "Configuration file co-evolution";
    const configuration = tabs("configuration-evolution", [
        { label: "Co-evolving pairs", panel: jointEditsPanel(history, api.repo, byPath) },
        { label: "Context file mirroring", panel: mirrorSection(data.mirrors, byPath) },
    ], views.configuration, label);
    configuration.element.className = "configuration-evolution maintenance-views";
    const items = [
        { label: "Commits", panel: commitsPanel(history) },
        { label, panel: configuration.element },
        { label: "Code co-evolution", ...codeEvolutionPanel(api) },
        { label: "References", ...referencesPanel(api, views.references) },
        { label: "Permission history", ...permissionHistoryPanel(api) },
    ];
    return { content, items };
}
