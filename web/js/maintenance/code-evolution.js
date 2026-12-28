import { getJson } from "../shared/api.js";
import { dateText } from "../shared/dates.js";
import { element, note, pathLink, textButton } from "../shared/dom.js";
import { NUMBER, fromFolder, isCount, plural } from "../shared/formatting.js";
import { scanProgress } from "../shared/loading.js";
import { scopeNote, typeSwatch } from "../shared/types.js";
import { codeEvolutionData } from "./code-evolution-data.js";

// GET /api/codeevolution?repo=owner/repo&sha=<commit> (handleCodeEvolution in agentlens_server/handlers/code_evolution_handler.cpp):
//   { "complete": bool,
//     "files": [{ path, link, folder, globs, last_config_change, window_start?, window_days?, code_commits,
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

// Older edits retain their date and have a separate window_start and window_days.
// Unfinished work includes progress { sha, remaining, more, history_pages, more_history,
//                                     rest_remaining?, message?, retry_at? }.

// Continue while the server saves more history pages or reduces the outstanding file lists.
export async function fetchCodeEvolution(query, sha, signal, update) {
    const url = "/api/codeevolution?" + query;
    let previousPages = 0;
    let previousRemaining = Infinity;
    while (!signal.aborted) {
        const data = await getJson(url, signal);
        if (signal.aborted) return;
        const progress = data.progress;
        if (progress && (!sha || progress.sha !== sha)) {
            throw new Error("The server returned a different commit.");
        }
        if (!progress || progress.more !== true || progress.message || progress.retry_at) return data;
        const pages = progress.history_pages ?? 0;
        const remaining = progress.remaining;
        if (!Number.isSafeInteger(pages) || pages < previousPages ||
            !Number.isSafeInteger(remaining) || remaining < 0 ||
            (remaining === 0 && !progress.more_history) ||
            (pages === previousPages && remaining >= previousRemaining)) {
            throw new Error("The commit scan stopped making progress.");
        }
        previousPages = pages;
        previousRemaining = remaining;
        update(data);
    }
}

function evolutionProgress(progress) {
    const parts = [];
    if (progress.more_history) {
        parts.push(plural(progress.history_pages, "folder history page") + " checked so far.");
    }
    if (progress.remaining > 0) parts.push(plural(progress.remaining, "commit") + " awaiting file details.");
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
        const content = codeEvolutionContent(codeEvolutionData(data));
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
// globs): scopes with the most changes since any file was edited come first,
// the ones with no code change since in a list that opens. The files of other types close the list.
function codeEvolutionContent({ moved, still, otherTypes, hasNoSource }) {
    const scope = scopeNote(["Context", "Rule"],
        "Agents load these at session start. Commands, subagents, skills, hooks and settings " +
        "do not have a clear scope, so they are left out of this analysis.");
    if (!moved.length && !still.length) {
        const content = [scope, note(hasNoSource
            ? "No context file or rule applies to source files, so there is no code to compare with."
            : "No context file or rule has commits to compare with.")];
        if (otherTypes.length > 0) content.push(notComparedList(otherTypes));
        return content;
    }

    const content = [scope,
                     note("Each count covers source changes after the file’s last edit, within the 365 days ending at the analyzed commit. " +
                          "Rules with globs count only matching files. " +
                          "Bot commits are excluded. Scopes are ranked by the largest count for any one file.")];
    if (moved.length === 0) content.push(note("No source file changed in the periods checked."));
    for (const group of moved) content.push(codeFolderBlock(group));
    if (still.length > 0) {
        const closed = document.createElement("details");
        closed.className = "chart-data";
        closed.appendChild(element("summary", plural(still.length, moved.length > 0 ? "other scope" : "scope") +
                                              " with no code changes in the periods checked"));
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
    for (const file of files) {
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

// "4 code commits", "4+ code commits" when not every commit could be checked, or
// "No code change".
function codeCount(file) {
    if (file.code_commits === 0 && file.complete !== false && !file.cut_off) return "No code change";
    return file.complete === false || file.cut_off ? file.code_commits + "+ code commits" : plural(file.code_commits, "code commit");
}

function countWithPeriod(file, period = " since") {
    return codeCount(file) + (file.window_start ? " in the last " + plural(file.window_days, "day") : period);
}

function codeFolderBlock(group) {
    const { folder, globs, files, newest, most, pending, cutOff } = group;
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
    const start = most.window_start || most.last_config_change;
    badge.title = "Commits that changed source files " + where + " since " + dateText(start) + " for " + most.path + ".";
    const incomplete = pending || cutOff;
    badge.append(most.code_commits === 0 && incomplete ? "No changes found yet · partial history"
        : countWithPeriod(most, most === newest ? " since the last edit" : " since an earlier edit"));
    head.append(title, badge);
    block.appendChild(head);

    const details = element("ul", "", "code-details");
    if (most !== newest) {
        details.append(editComparison(most), editComparison(newest));
    } else {
        details.appendChild(element("li", files.length === 1
            ? "Last edited " + dateText(newest.last_config_change)
            : "Last edit to one of them " + dateText(newest.last_config_change) + " (" + fromFolder(folder, newest.path) + ")"));
    }
    if (most.code_commits > 0) details.appendChild(changeSummary(most));
    block.appendChild(details);

    if (cutOff) block.appendChild(note("Some histories were cut short. Only the newest changes could be counted."));
    if (pending) block.appendChild(note("Some commits are still unchecked, so there may be more code changes."));

    if (most === newest || files.length > 2) block.appendChild(codeFileList(files));
    return block;
}

function editComparison(file) {
    const item = element("li", "", "reference-head");
    item.append(pathLink(file), " · edited " + dateText(file.last_config_change) + " · ",
                element("strong", countWithPeriod(file).toLowerCase()));
    return item;
}

// Distinct source files can be unknown even when the commit count is available.
function changeSummary(file) {
    const changed = isCount(file.source_files) ? plural(file.source_files, "source file") : "source files";
    const since = file.cut_off ? "From " + dateText(file.first_code_change) + " on, "
                               : "Since " + dateText(file.window_start || file.last_config_change) + ", ";
    const first = file.complete === false || file.cut_off ? "" : " · first " + dateText(file.first_code_change);
    const count = (file.complete === false ? "at least " : "") + plural(file.code_commits, "commit");
    return element("li", since + count + " changed " + changed +
                          first + " · latest " + dateText(file.last_code_change));
}

// The folder's files, each with its own last edit and the code changes since: one line for a
// single file, a list that opens for more.
function codeFileList(files) {
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const file of files) {
        const item = document.createElement("li");
        item.className = "reference-row reference-head";
        item.append(pathLink(file), element("span", "last edited " + dateText(file.last_config_change) + " · " +
                                                    countWithPeriod(file).toLowerCase(), "mirror-detail"));
        list.appendChild(item);
    }
    if (files.length === 1) return list;

    const group = document.createElement("details");
    group.className = "chart-data reference-all";
    group.append(element("summary", plural(files.length, "file")), list);
    return group;
}
