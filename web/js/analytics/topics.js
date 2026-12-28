import { getJson } from "../shared/api.js";
import { element, note, pathLink } from "../shared/dom.js";
import { isCount, isObject, plural } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { countCell, meter, statRow, statsTable } from "../shared/tables.js";
import { scopeNote } from "../shared/types.js";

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

// The categories of the study, in its order, with its description (Table 3).
const TOPICS = {
    system_overview:                { label: "System overview",
                                      hint: "A general overview of the system, or its key features." },
    ai_integration:                 { label: "AI integration",
                                      hint: "How the coding agent should behave, and how to use other AI tools." },
    documentation:                  { label: "Documentation",
                                      hint: "Other documents, links or references to read." },
    architecture:                   { label: "Architecture",
                                      hint: "The high-level structure, design principles or key components." },
    implementation_details:         { label: "Implementation details",
                                      hint: "How to write the code, coding style included." },
    build_and_run:                  { label: "Build and run",
                                      hint: "How to compile and run the application, often with its commands." },
    testing:                        { label: "Testing",
                                      hint: "How to run the automated tests." },
    configuration_and_environments: { label: "Configuration and environments",
                                      hint: "Configuring the system, setting up development or production." },
    devops:                         { label: "DevOps",
                                      hint: "Deployment, releases and operations, such as CI/CD pipelines." },
    development_process:            { label: "Development process",
                                      hint: "The development workflow, such as how to use Git." },
    project_management:             { label: "Project management",
                                      hint: "Planning, organizing and managing the project." },
    maintenance:                    { label: "Maintenance",
                                      hint: "Keeping the system maintainable: readability, finding and fixing bugs." },
    debugging:                      { label: "Debugging",
                                      hint: "Error handling, and finding and fixing issues." },
    performance:                    { label: "Performance",
                                      hint: "System performance and optimizations." },
    security:                       { label: "Security",
                                      hint: "Security considerations, vulnerabilities and best practices." },
    ui_ux:                          { label: "UI/UX",
                                      hint: "The user interface and user experience." },
};

// The study's groups of topics, in its order.
const TOPIC_GROUPS = [
    { label: "General",        topics: ["system_overview", "ai_integration", "documentation"] },
    { label: "Implementation", topics: ["architecture", "implementation_details"] },
    { label: "Build",          topics: ["build_and_run", "testing", "configuration_and_environments", "devops"] },
    { label: "Management",     topics: ["development_process", "project_management"] },
    { label: "Quality",        topics: ["maintenance", "debugging", "performance", "security", "ui_ux"] },
];

export function topicsPanel({ repo, query }) {
    return lazyPanel("topics", "Reading the context files of " + repo + "…",
        (signal) => getJson("/api/topics?" + query, signal), topicsContent);
}

// "Testing · Architecture", in the study's order; unknown names are skipped.
function topicLabels(names) {
    return (Array.isArray(names) ? names : []).filter((t) => TOPICS[t]).map((t) => TOPICS[t].label).join(" · ");
}

// An explanation, the share of files per topic, then each file's
// topics and the headings no topic matched, in lists that open.
function topicsContent(data) {
    const files = Array.isArray(data.files) ? data.files.filter((f) => isObject(f) && typeof f.path === "string") : [];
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

    const read = isCount(data.files_read) ? data.files_read : files.filter((f) => f.read).length;
    if (data.complete === false) content.push(note("Some files couldn't be read. Reload to try again."));
    if (read > 0) content.push(topicsTable(isObject(data.counts) ? data.counts : {}, files, read));
    if (isCount(data.without_headings) && data.without_headings > 0) {
        content.push(note(plural(data.without_headings, "file") + " without headings count in no topic."));
    }

    content.push(topicFiles(files));
    const unclassified = Array.isArray(data.unclassified)
        ? data.unclassified.filter((u) => isObject(u) && typeof u.heading === "string" && isCount(u.count)) : [];
    if (unclassified.length > 0) content.push(unclassifiedHeadings(unclassified));
    return content;
}

// The groups of the study, each with how many files have at least one of its topics, and its
// topics underneath, the most common first. General, Implementation and Build on the left,
// Management and Quality on the right; one under the other when there is no room.
function topicsTable(counts, files, read) {
    const count = (name) => (isCount(counts[name]) ? counts[name] : 0);

    const wrap = document.createElement("div");
    wrap.appendChild(element("p", "Share of the " + plural(read, "context file") + " read. A group counts " +
                                  "each file once.", "topics-caption"));
    const grid = document.createElement("div");
    grid.className = "topics-grid";
    for (const column of [TOPIC_GROUPS.slice(0, 3), TOPIC_GROUPS.slice(3)]) {
        const table = statsTable(["Topic", "Files"]);
        table.tBodies[0].remove();   // one body per group instead
        for (const group of column) {
            const body = table.createTBody();
            body.className = "topic-group";

            const inGroup = files.filter((f) => Array.isArray(f.topics) && f.topics.some((t) => group.topics.includes(t)));
            const head = document.createDocumentFragment();
            const name = element("span", group.label);
            name.title = "Files with at least one of: " + group.topics.map((t) => TOPICS[t].label).join(", ");
            head.append(name, meter(inGroup.length / read));
            const headRow = statRow(head, countCell(inGroup.length, read));
            headRow.className = "topic-group-head";
            body.appendChild(headRow);

            const sorted = [...group.topics].sort((a, b) => count(b) - count(a) ||
                                                            group.topics.indexOf(a) - group.topics.indexOf(b));
            for (const topic of sorted) {
                const label = element("span", TOPICS[topic].label);
                label.title = TOPICS[topic].hint;
                const row = statRow(label, countCell(count(topic), read));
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
    for (const file of [...files].sort((a, b) => a.path.localeCompare(b.path))) {
        const block = document.createElement("div");
        block.className = "mirror-group";
        const head = document.createElement("div");
        head.className = "mirror-head reference-head";
        const found = file.read === false ? "couldn't be read"
                    : topicLabels(file.topics) || (Array.isArray(file.headings) && file.headings.length > 0
                                                   ? "no topic found" : "no headings");
        head.append(pathLink(file), element("span", found, "mirror-detail"));
        block.appendChild(head);

        const headings = Array.isArray(file.headings) ? file.headings.filter((h) => isObject(h) && typeof h.text === "string") : [];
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
        const labels = topicLabels(heading.topics);
        const found = !labels ? "no topic" : heading.inherited === true ? labels + " (from its section)" : labels;
        item.append(element("span", "line " + heading.line, "reference-line"),
                    element("code", "#".repeat(isCount(heading.level) ? heading.level : 1) + " " + heading.text,
                            "reference-text"),
                    element("span", found, "mirror-detail"));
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
