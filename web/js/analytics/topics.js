import { getJson } from "../shared/api.js";
import { element, note, pathLink } from "../shared/dom.js";
import { isCount, plural } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { countCell, meter, statRow, statsTable } from "../shared/tables.js";
import { scopeNote } from "../shared/types.js";
import { topicData } from "./topic-data.js";

// GET /api/topics?repo=owner/repo&sha=<commit> (handleTopics in agentlens_server/handlers/topics_handler.cpp):
//   { "complete": bool, "files_read": n, "without_headings": n,
//     "counts": { "<topic>": files, ... },
//     "files": [{ path, link, read, title, topics: [topic, ...],
//                 headings: [{ text, level, line, topics: [topic, ...], inherited }] }],
//     "unclassified": [{ heading, count }] }
// Only the Markdown context files (CLAUDE.md, AGENTS.md, ...) are read. A heading's topics
// come from its words (agentlens_server/analytics/topics.cpp); inherited: it had none of its
// own and takes its section's.

const TOPICS_STUDY_URL = "https://dl.acm.org/doi/10.1145/3840295";

export function topicsPanel({ repo, query }) {
    return lazyPanel("topics", "Reading the context files of " + repo + "…",
        (signal) => getJson("/api/topics?" + query, signal), (data) => topicsContent(topicData(data)));
}

// An explanation, the share of files per topic, then each file's
// topics and the headings no topic matched, in lists that open.
function topicsContent({ files, groups, read, incomplete, withoutHeadings, unclassified }) {
    if (files.length === 0) return [note("No context file written in Markdown (CLAUDE.md, AGENTS.md, ...) to read.")];

    const intro = note("Topics mentioned in Context files, from markdown headings. Uses the 16 categories of ");
    // A fixed address, not one from the server: safeLink only allows GitHub's.
    const study = element("a", "Agent READMEs study");
    study.href = TOPICS_STUDY_URL;
    study.target = "_blank";
    study.rel = "noopener noreferrer";
    intro.append(study, ". ");
    intro.append("A heading matches a topic with a regular expression, so a section may cover more than its title says.");
    const content = [scopeNote(["Context"], "The 16 categories come from a study of context files."), intro];

    if (incomplete) content.push(note("Some files couldn't be read. Reload to try again."));
    if (read > 0) content.push(topicsTable(groups, read));
    if (withoutHeadings > 0) {
        content.push(note(plural(withoutHeadings, "file") + " without headings count in no topic."));
    }

    content.push(topicFiles(files));
    if (unclassified.length > 0) content.push(unclassifiedHeadings(unclassified));
    return content;
}

// The groups of the study, each with how many files have at least one of its topics, and its
// topics underneath, the most common first. General, Implementation and Build on the left,
// Management and Quality on the right; one under the other when there is no room.
function topicsTable(groups, read) {
    const wrap = document.createElement("div");
    wrap.appendChild(element("p", "Share of the " + plural(read, "context file") + " read. A group counts " +
                                  "each file once.", "topics-caption"));
    const grid = document.createElement("div");
    grid.className = "topics-grid";
    for (const column of [groups.slice(0, 3), groups.slice(3)]) {
        const table = statsTable(["Topic", "Files"]);
        table.tBodies[0].remove();   // one body per group instead
        for (const group of column) {
            const body = table.createTBody();
            body.className = "topic-group";

            const head = document.createDocumentFragment();
            const name = element("span", group.label);
            name.title = "Files with at least one of: " + group.labels.join(", ");
            head.append(name, meter(group.count / read));
            const headRow = statRow(head, countCell(group.count, read));
            headRow.className = "topic-group-head";
            body.appendChild(headRow);

            for (const topic of group.topics) {
                const label = element("span", topic.label);
                label.title = topic.hint;
                const row = statRow(label, countCell(topic.count, read));
                row.className = "topic-row";
                body.appendChild(row);
            }
        }
        grid.appendChild(table);
    }
    wrap.appendChild(grid);
    return wrap;
}

// Each file with its topics; its headings, and which topics they gave, in a list that opens.
function topicFiles(files) {
    const group = document.createElement("details");
    group.className = "chart-data";
    group.appendChild(element("summary", "Topics of each file"));
    for (const { file, summary, headings } of files) {
        const block = document.createElement("div");
        block.className = "mirror-group";
        const head = document.createElement("div");
        head.className = "mirror-head reference-head";
        head.append(pathLink(file), element("span", summary, "mirror-detail"));
        block.appendChild(head);

        if (headings.length > 0) block.appendChild(headingList(headings));
        group.appendChild(block);
    }
    return group;
}

// "line 12  ## Testing  Testing", closed.
function headingList(headings) {
    const details = document.createElement("details");
    details.className = "chart-data reference-all";
    details.appendChild(element("summary", plural(headings.length, "heading")));
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const heading of headings) {
        const item = document.createElement("li");
        item.className = "reference-row";
        item.append(element("span", "line " + heading.line, "reference-line"),
                    element("code", "#".repeat(isCount(heading.level) ? heading.level : 1) + " " + heading.text,
                            "reference-text"),
                    element("span", heading.found, "mirror-detail"));
        list.appendChild(item);
    }
    details.appendChild(list);
    return details;
}

// The headings no topic matched, the most frequent first (as cleaned by the server).
function unclassifiedHeadings(unclassified) {
    const group = document.createElement("details");
    group.className = "chart-data";
    group.appendChild(element("summary", plural(unclassified.length, "heading") + " with no topic"));
    group.appendChild(note("Counted in no topic. Most are names specific to the project; some show words " +
                           "the topic lists miss."));
    const list = document.createElement("ul");
    list.className = "reference-list";
    for (const { heading, count } of unclassified) {
        const item = document.createElement("li");
        item.className = "reference-row";
        item.append(element("code", heading, "reference-text"));
        if (count > 1) item.append(element("span", "in " + plural(count, "place"), "mirror-detail"));
        list.appendChild(item);
    }
    group.appendChild(list);
    return group;
}
