import { FULL_DATE } from "../shared/dates.js";
import { element, note, pathLink, safeLink, textButton } from "../shared/dom.js";
import { plural } from "../shared/formatting.js";
import { typeSwatch } from "../shared/types.js";
import { MAX_FILES_PER_EDIT, MIN_SHARED_EDITS, groupPairs, pairsForSelection } from "./joint-edits-data.js";

const PAGE_SIZE = 5;

export function jointEditList({ pairs, bulk }, type, repo, byPath) {
    const box = element("details", "", "joint-edits");
    const explanation = "Pairs with at least " + MIN_SHARED_EDITS + " shared commits in the available history. " +
        "Counts exclude commits touching more than " + MAX_FILES_PER_EDIT + " configuration files" +
        (bulk ? " (" + bulk + " excluded across the repository)." : ".");

    function setFile(path) {
        const visible = pairsForSelection(pairs, type, path);
        const { repository, plugins } = groupPairs(visible);
        const scope = path !== null ? " · " + path : type ? " · " + type : "";
        const summary = document.createElement("summary");
        summary.append(element("strong", "Changed together"), " · " + plural(visible.length, "pair") + scope);
        box.replaceChildren(summary, note(explanation));
        if (!visible.length) return;

        const top = repository[0] || plugins[0];
        const preview = element("span", "", "joint-preview");
        preview.append(element("span", top.first.path + " + " + top.second.path),
                       element("strong", top.count + " shared commits"));
        summary.appendChild(preview);
        if (repository.length) box.appendChild(pairList(repository, repo, byPath));
        if (plugins.length) {
            const label = "Pairs between plugin files (" + plugins.length + ")";
            if (repository.length) {
                const extra = element("details", "", "joint-plugins");
                extra.append(element("summary", label), pairList(plugins, repo, byPath));
                box.appendChild(extra);
            } else {
                box.append(element("h4", label, "maintenance-heading"), pairList(plugins, repo, byPath));
            }
        }
    }

    setFile(null);
    return { element: box, setFile };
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
