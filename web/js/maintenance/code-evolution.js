import { getJson } from "../shared/api.js";
import { dateText } from "../shared/dates.js";
import { element, note, pathLink, textButton } from "../shared/dom.js";
import { NUMBER, fromFolder, isCount, isObject, plural } from "../shared/formatting.js";
import { scanProgress } from "../shared/loading.js";
import { scopeNote, typeSwatch } from "../shared/types.js";

// GET /api/codeevolution?repo=owner/repo&sha=<commit> (handleCodeEvolution in agentlens_server/handlers/code_evolution_handler.cpp):
//   { "complete": bool,
//     "files": [{ path, link, folder, globs, last_config_change, code_commits,
//                 source_files (null if unknown), first_code_change, last_code_change, complete,
//                 cut_off (more commits than are fetched: only the newest were counted) }],
//     "no_source": [path, ...],
//     "not_compared": [{ path, type, link }] }
// One entry per config file, shown grouped by folder and globs. folder is the folder it applies to,
// subfolders included ("" is the whole repository). globs: a rule's frontmatter globs, from the
// repository root, which narrow it to the files they match ([] for the whole folder). code_commits counts the commits after the file last changed that
// changed source files there: docs, lockfiles, config files and bot commits don't count.
// no_source: config files applying to no source file (a folder with none, or globs matching none), left out.
// not_compared: config files of the types not compared with the code (only context files and
// rules are), shown in a list that opens.
// Fetched the first time the tab shows, each time the card opens (the server caches it).

// Unfinished work includes progress { sha, remaining, more, rest_remaining?, message?, retry_at? }.
// A final result can still have complete=false when a history was cut off.

// Only continue when the server has saved progress and there are fewer commits left.
export async function fetchCodeEvolution(query, sha, signal, update) {
    const url = "/api/codeevolution?" + query;
    let previous = Infinity;
    while (!signal.aborted) {
        const data = await getJson(url, signal);
        if (signal.aborted) return;
        const progress = data.progress;
        if (progress && (!sha || progress.sha !== sha)) {
            throw new Error("The server returned a different commit.");
        }
        if (!progress || progress.more !== true || progress.message || progress.retry_at) return data;
        if (!Number.isSafeInteger(progress.remaining) || progress.remaining <= 0 || progress.remaining >= previous) {
            throw new Error("The commit scan stopped making progress.");
        }
        previous = progress.remaining;
        update(data);
    }
}

function evolutionProgress(progress) {
    const parts = [];
    if (progress.remaining > 0) parts.push(plural(progress.remaining, "commit") + " left to check.");
    if (Number.isSafeInteger(progress.rest_remaining)) {
        parts.push(NUMBER.format(progress.rest_remaining) + " GitHub REST requests remaining.");
    }
    return parts.join(" ");
}

export function codeEvolutionPanel(api) {
    const panel = element("div", "", "code-evolution");
    let scan = null;

    function load() {
        if (scan) return;
        if (api.partial) {
            panel.replaceChildren(note("Code co-evolution will start when the repository scan finishes."));
            return;
        }
        scan = new AbortController();
        return runScan(panel, api, scan, resume);
    }

    function cancel() {
        scan?.abort();
        scan = null;
    }

    function resume() {
        cancel();
        return load();
    }

    return { panel, load, cancel };
}

async function runScan(box, api, scan, resumeScan) {
    const notice = element("div", "", "notice");
    const progress = scanProgress(notice, "Checking code changes in " + api.repo + "…", scan, true);
    const { status } = progress;
    if (box.firstChild?.classList.contains("notice")) box.firstChild.remove();
    box.prepend(notice);

    function render(data) {
        const content = codeEvolutionContent(Array.isArray(data.files) ? data.files : [],
                                             Array.isArray(data.no_source) ? data.no_source : [],
                                             Array.isArray(data.not_compared) ? data.not_compared : []);
        while (notice.nextSibling) notice.nextSibling.remove();
        box.append(...content);
    }

    let message = "";
    let retryAt = 0;
    try {
        const data = await fetchCodeEvolution(api.query, api.sha, scan.signal, (partial) => {
            render(partial);
            status.textContent = "Checking commits in the background. " + evolutionProgress(partial.progress);
        });
        if (data && !scan.signal.aborted) {
            render(data);
            if (!data.progress) {
                notice.remove();
                return;
            }
            message = (data.progress.message || "Analysis paused.") + " " + evolutionProgress(data.progress);
            retryAt = data.progress.retry_at || 0;
        }
    } catch (err) {
        message = err.message;
    } finally {
        progress.finish();
    }
    if (!notice.isConnected) return;
    status.textContent = scan.signal.aborted ? "Commit scan stopped." : message;
    const resume = textButton("Resume", resumeScan);
    const wait = retryAt * 1000 - Date.now();
    if (wait > 0) {
        status.textContent += " Resume after " + new Date(retryAt * 1000).toLocaleTimeString() + ".";
        resume.disabled = true;
        const cooldown = setTimeout(() => { resume.disabled = false; }, wait + 1000);
        scan.signal.addEventListener("abort", () => clearTimeout(cooldown), { once: true });
    }
    notice.replaceChildren(status, " ", resume);
}

// An explanation, then one block per scope that config files apply to (a folder, or a rule's
// globs): the scopes whose code moved most since their files were last edited come first,
// the ones with no code change since in a list that opens. The files of other types close the list.
function codeEvolutionContent(files, noSource, notCompared) {
    const known = files.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.folder === "string" &&
                                      isCount(f.code_commits));
    const leftOut = noSource.filter((path) => typeof path === "string");
    const otherTypes = notCompared.filter((f) => isObject(f) && typeof f.path === "string" && typeof f.type === "string");
    const scope = scopeNote(["Context", "Rule"],
        "Agents load these at session start. Commands, subagents, skills, hooks and settings " +
        "do not have a clear scope, so they are left out of this analysis.");
    if (known.length === 0) {
        const content = [scope, note(leftOut.length > 0
            ? "No context file or rule applies to source files, so there is no code to compare with."
            : "No context file or rule has commits to compare with.")];
        if (otherTypes.length > 0) content.push(notComparedList(otherTypes));
        return content;
    }

    // scope (folder and globs) -> its files, each scope summed up by its most recently edited file.
    const byScope = new Map();
    for (const file of known) {
        const globs = Array.isArray(file.globs) ? file.globs.filter((g) => typeof g === "string") : [];
        const key = file.folder + "\n" + globs.join("\n");
        if (!byScope.has(key)) byScope.set(key, { folder: file.folder, globs, files: [] });
        byScope.get(key).files.push(file);
    }
    const groups = [...byScope.values()].map((g) => ({ ...g, newest: newestEdit(g.files) }));
    groups.sort((a, b) => b.newest.code_commits - a.newest.code_commits || a.folder.localeCompare(b.folder) ||
                          a.globs.length - b.globs.length || a.globs.join().localeCompare(b.globs.join()));

    // No code change since the last edit (and every commit checked): nothing to look at, so
    // in a list that opens. Incomplete ones stay in view: they may have changes not counted yet.
    const moved = groups.filter((g) => g.newest.code_commits > 0 || g.newest.complete === false);
    const still = groups.filter((g) => !moved.includes(g));

    const content = [scope,
                     note("Code changes made in each folder after its configuration files were last edited. " +
                          "A rule with globs only counts the files they match. " +
                          "Only source files count, bot commits are left out.")];
    if (moved.length === 0) content.push(note("No source file changed since the configuration files were last edited."));
    for (const group of moved) content.push(codeFolderBlock(group));
    if (still.length > 0) {
        const closed = document.createElement("details");
        closed.className = "chart-data";
        closed.appendChild(element("summary", plural(still.length, moved.length > 0 ? "other scope" : "scope") +
                                              " with no code change since the last edit"));
        for (const group of still) closed.appendChild(codeFolderBlock(group));
        content.push(closed);
    }
    if (otherTypes.length > 0) content.push(notComparedList(otherTypes));
    return content;
}

// A closed list of the configuration files not compared with the code, one line each:
// the path, then its type ("Skill") after the type's color dot.
function notComparedList(files) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const item = document.createElement("li");
        item.className = "reference-row reference-head";
        const type = element("span", "", "mirror-detail");
        type.append(typeSwatch(file.type), file.type);
        item.append(pathLink(file), type);
        list.appendChild(item);
    }
    const group = document.createElement("details");
    group.className = "chart-data";
    group.append(element("summary", plural(files.length, "other configuration file") + " not compared"), list);
    return group;
}

// The file edited last: the folder's configuration as it stands.
function newestEdit(files) {
    return files.reduce((newest, f) => f.last_config_change > newest.last_config_change ? f : newest);
}

// "4 code commits", "4+ code commits" when not every commit could be checked, or
// "No code change".
function codeCount(file) {
    if (file.code_commits === 0 && file.complete !== false) return "No code change";
    return file.complete === false ? file.code_commits + "+ code commits" : plural(file.code_commits, "code commit");
}

function codeFolderBlock(group) {
    const { folder, globs, files, newest } = group;
    // Same frame as the mirrored files' blocks.
    const block = document.createElement("div");
    block.className = "mirror-group";

    const head = document.createElement("div");
    head.className = "mirror-head";
    const title = document.createElement("span");
    title.className = "code-scope";
    // "Files that apply to packages/web/", "to the whole repository", or to a rule's globs:
    // "Files that apply to src/api/**, test/api/**".
    title.append("Files that apply to ");
    if (globs.length > 0) {
        globs.forEach((glob, i) => {
            if (i > 0) title.append(", ");
            title.append(element("code", glob, "mirror-folder"));
        });
    } else {
        title.append(folder ? element("span", folder + "/", "mirror-folder") : "the whole repository");
    }
    // A fact, not a verdict: no icon. The commit dates can't tell whether the files still
    // match the code.
    const badge = document.createElement("span");
    badge.className = "status-badge";
    const where = globs.length > 0 ? "matching " + globs.join(", ") : "in " + (folder ? folder + "/" : "the repository");
    badge.title = "Commits that changed source files " + where +
                  " after the most recent edit to one of these files.";
    badge.append(codeCount(newest) + " since the last edit");
    head.append(title, badge);
    block.appendChild(head);

    const details = document.createElement("ul");
    details.className = "code-details";
    details.appendChild(element("li", files.length === 1
        ? "Last edited " + dateText(newest.last_config_change)
        : "Last edit to one of them " + dateText(newest.last_config_change) + " (" + fromFolder(folder, newest.path) + ")"));
    if (newest.code_commits > 0) {
        // source_files is null when some commits were counted without fetching their files.
        // Cut off: the oldest commit counted isn't the first one since the edit, only as far
        // back as the fetch went.
        const changed = isCount(newest.source_files) ? plural(newest.source_files, "source file") : "source files";
        const since = newest.cut_off === true ? "From " + dateText(newest.first_code_change) + " on, " : "Since then, ";
        const first = newest.cut_off === true ? "" : " · first " + dateText(newest.first_code_change);
        details.appendChild(element("li", since + plural(newest.code_commits, "commit") + " changed " + changed +
                                          first + " · latest " + dateText(newest.last_code_change)));
    }
    block.appendChild(details);

    if (newest.cut_off === true) {
        block.appendChild(note("Too many changes since the edit: " +
                               "only the most recent were counted."));
    } else if (newest.complete === false) {
        block.appendChild(note("Some commits are still unchecked, so there may be more code changes."));
    }

    block.appendChild(codeFileList(files));
    return block;
}

// The folder's files, each with its own last edit and the code changes since: one line for a
// single file, a list that opens for more.
function codeFileList(files) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const item = document.createElement("li");
        item.className = "reference-row reference-head";
        item.append(pathLink(file), element("span", "last edited " + dateText(file.last_config_change) + " · " +
                                                    codeCount(file).toLowerCase() + " since", "mirror-detail"));
        list.appendChild(item);
    }
    if (files.length === 1) return list;

    const group = document.createElement("details");
    group.className = "chart-data reference-all";
    group.append(element("summary", plural(files.length, "file")), list);
    return group;
}
