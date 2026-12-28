import { FULL_DATE } from "../shared/dates.js";
import { element, note, pathLink, statusIcon } from "../shared/dom.js";
import { fromFolder, isCount, plural } from "../shared/formatting.js";
import { scopeNote } from "../shared/types.js";

// The hint is the badge's hover text.
const MIRROR_STATUS = {
    identical:        { label: "Identical",        icon: "identical",
                        hint: "The copies have the same content, byte for byte." },
    updated_together: { label: "Updated together", icon: "good",
                        hint: "No copy missed a change to the others. Their content may still differ." },
    drifting:         { label: "Drifting",         icon: "warning",
                        hint: "A copy missed one or two changes to the others." },
    stale:            { label: "Stale",            icon: "serious",
                        hint: "A copy missed three or more changes to the others." },
    linked:           { label: "Linked",           icon: "linked",
                        hint: "Only one real copy: the others are symlinks or small pointers to it." },
};

/**
 * Only symlinks have a target, relative to the repo root or empty if unknown.
 * @typedef {{ path: string, role: "copy" | "symlink" | "pointer", behind: number, last_change: string, target?: string }} MirrorFile
 * @typedef {{ folder: string, status: keyof typeof MIRROR_STATUS, behind: number, complete: boolean, files: MirrorFile[] }} MirrorGroup
 */

// One block per folder with mirrored files: the folder, its status (icon and words,
// never color alone), and each file with how far behind it is. Null when there are none.
// The tab names it, so no title: an explanation, then one block per folder. A note
// instead when no folder has two context files.
/** @param {MirrorGroup[]} groups */
export function mirrorSection(groups, maintenanceFiles) {
    const section = document.createElement("section");
    section.className = "mirrors";
    section.setAttribute("aria-label", "Context file co-evolution");
    section.appendChild(scopeNote(["Context"], "Each agent reads its own context file, so a folder may have several saying the same."));
    if (!Array.isArray(groups) || groups.length === 0) {
        section.appendChild(note("No folder has context files for more than one agent, so there is nothing to compare."));
        return section;
    }
    section.appendChild(note("Context files in the same folder targeting different agents. " +
                             "A file is behind when another is updated more recently."));
    for (const group of groups) section.appendChild(mirrorGroup(group, maintenanceFiles));
    return section;
}

/** @param {MirrorGroup} group */
function mirrorGroup(group, maintenanceFiles) {
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head";
    head.append(element("span", group.folder ? group.folder + "/" : "Repository root", "mirror-folder"),
                statusBadge(group.status, group.behind));
    block.appendChild(head);

    const list = document.createElement("ul");
    list.className = "mirror-files";
    for (const file of Array.isArray(group.files) ? group.files : []) {
        const item = document.createElement("li");
        // The path from the group's folder (".claude/CLAUDE.md"), linking to the whole file.
        const shown = fromFolder(group.folder, file.path);
        const known = maintenanceFiles.get(file.path);
        item.append(known ? pathLink(Object.assign({}, known, { path: shown })) : element("span", shown, "path"),
                    element("span", mirrorDetail(file, group), "mirror-detail"));
        list.appendChild(item);
    }
    block.appendChild(list);

    if (group.complete === false) {
        block.appendChild(note("Some history was cut off, so a copy may be further behind than shown."));
    }
    return block;
}

// An identical group's copies have the same content, so none of them is behind.
function mirrorDetail(file, group) {
    if (file.role === "symlink") {
        return file.target ? "symlink to " + fromFolder(group.folder, file.target)
                           : "symlink: always the same as the file it points to";
    }
    if (file.role === "pointer") return "pointer: too small to hold instructions itself";
    const changed = file.last_change ? "last changed " + FULL_DATE.format(new Date(file.last_change)) : "";
    if (group.status === "identical") return ["same content", changed].filter(Boolean).join(" · ");
    if (!isCount(file.behind) || file.behind === 0) return ["up to date", changed].filter(Boolean).join(" · ");
    return [plural(file.behind, "change") + " behind", changed].filter(Boolean).join(" · ");
}

function statusBadge(status, behind) {
    const known = MIRROR_STATUS[status] || { label: String(status), icon: "linked", hint: "" };
    const badge = document.createElement("span");
    badge.className = "status-badge";
    if (known.hint) badge.title = known.hint;
    const text = (status === "drifting" || status === "stale") && isCount(behind)
        ? known.label + " · " + plural(behind, "change") + " behind"
        : known.label;
    badge.append(statusIcon(known.icon), text);
    return badge;
}
