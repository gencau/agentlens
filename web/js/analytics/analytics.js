import { createCard, tabs } from "../shared/tabs.js";
import { overviewPanel } from "./overview.js";
import { permissionsPanel } from "./permissions/permissions.js";
import { timelinePanel } from "./timeline.js";
import { topicsPanel } from "./topics.js";

export function buildAnalytics(api, overview, previous) {
    const card = createCard("analytics", "Analytics", { previous, onOpen: () => panels.load() });
    const panels = tabs("analytics", [
        { label: "Overview", panel: overviewPanel(overview) },
        { label: "Timeline", ...timelinePanel(api) },
        { label: "Topics", ...topicsPanel(api) },
        { label: "Permissions", ...permissionsPanel(api) },
    ], card.state);
    card.element.appendChild(panels.element);
    return { ...card, dispose: panels.cancel };
}
