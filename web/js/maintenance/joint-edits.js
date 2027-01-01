import { FULL_DATE } from "../shared/dates.js";
import { element, note, pathLink, safeLink, textButton } from "../shared/dom.js";
import { plural } from "../shared/formatting.js";
import { typeSwatch } from "../shared/types.js";
import { MAX_FILES_PER_EDIT, MIN_SHARED_EDITS, groupPairs, jointEdits, pairsForSelection } from "./joint-edits-data.js";

const PAGE_SIZE = 5;

/** @param {ReturnType<typeof import("./commit-data.js").readCommits>} history */
export function jointEditsPanel(history, repo, byPath) {
    const { pairs, bulk } = jointEdits(history);
    const panel = element("div", "", "joint-edits");
    const explanation = "Configuration files that changed together in at least " + MIN_SHARED_EDITS + " commits. " +
        "Counts exclude commits touching more than " + MAX_FILES_PER_EDIT + " configuration files" +
        (bulk ? " (" + bulk + " excluded across the repository)." : ".");
    panel.appendChild(note(explanation));
    if (!pairs.length) {
        panel.appendChild(note("No pairs met these criteria in the available history."));
        return panel;
    }

    const paths = new Set();
    for (const { first, second } of pairs) {
        paths.add(first.path);
        paths.add(second.path);
    }
    const files = history.byFile.filter((file) => paths.has(file.path)).sort((a, b) => a.path.localeCompare(b.path));
    const types = new Set(files.map((file) => file.type));
    const controls = element("div", "", "history-controls");
    const type = document.createElement("select");
    const file = document.createElement("select");
    const count = element("strong", "", "maintenance-heading");
    count.setAttribute("aria-live", "polite");
    const results = document.createElement("div");

    function showPairs() {
        const visible = pairsForSelection(pairs, type.value || null, file.value || null);
        count.textContent = plural(visible.length, "pair");
        results.replaceChildren(...pairGroups(visible, repo, byPath));
    }

    function showType() {
        const matching = files.filter((f) => !type.value || f.type === type.value);
        setOptions(file, "All files", matching.map((f) => f.path));
        showPairs();
    }

    setOptions(type, "All types", history.types.map(([name]) => name).filter((name) => types.has(name)));
    type.setAttribute("aria-label", "Filter pairs by file type");
    file.setAttribute("aria-label", "Filter pairs by file");
    type.addEventListener("change", showType);
    file.addEventListener("change", showPairs);
    controls.appendChild(count);
    if (types.size > 1) controls.appendChild(type);
    controls.appendChild(file);
    panel.append(controls, results);
    showType();
    return panel;
}

function setOptions(select, label, values) {
    const all = element("option", label);
    all.value = "";
    select.replaceChildren(all);
    for (const value of values) {
        const option = element("option", value);
        option.value = value;
        select.appendChild(option);
    }
}

function pairGroups(pairs, repo, byPath) {
    const { repository, plugins } = groupPairs(pairs);
    const groups = [];
    if (repository.length) groups.push(pairList(repository, repo, byPath));
    if (plugins.length) {
        const label = "Pairs between plugin files (" + plugins.length + ")";
        if (repository.length) {
            const extra = element("details", "", "joint-plugins");
            extra.append(element("summary", label), pairList(plugins, repo, byPath));
            groups.push(extra);
        } else {
            groups.push(element("h4", label, "maintenance-heading"), pairList(plugins, repo, byPath));
        }
    }
    return groups;
}

function pairList(pairs, repo, byPath) {
    const group = document.createElement("div");
    const list = element("ol", "", "joint-list");
    let shown = 0;
    function showMore() {
        for (const pair of pairs.slice(shown, shown + PAGE_SIZE)) {
            list.appendChild(pairRow(pair, repo, byPath));
            shown++;
        }
        if (shown === pairs.length) more.remove();
        else more.textContent = "Show more pairs (" + shown + " of " + pairs.length + " shown)";
    }
    const more = textButton("", showMore);
    group.append(list, more);
    showMore();
    return group;
}

function pairRow({ first, second, count, last }, repo, byPath) {
    const item = element("li", "", "mirror-group");
    const url = "https://github.com/" + repo + "/commit/" + encodeURIComponent(last.sha);
    const head = element("div", "", "mirror-head");
    head.append(element("strong", count + " shared commits"),
                safeLink(url, "Last shared commit " + FULL_DATE.format(last.date) + " · " + last.sha.slice(0, 7), "intro-date"));
    item.appendChild(head);
    for (const file of [first, second]) {
        const row = element("div", "", "joint-file reference-head");
        const changes = file.type + " · " + plural(file.total, "commit") + " · " + file.since + " since then";
        row.append(typeSwatch(file.type), pathLink(byPath.get(file.path) || file),
                   element("span", changes, "mirror-detail"));
        item.appendChild(row);
    }
    if (!first.complete || !second.complete) item.appendChild(note("Partial history. Other shared commits may be missing."));
    return item;
}
