import { isCount, isObject } from "../shared/formatting.js";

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

// "Testing · Architecture", in the study's order; unknown names are skipped.
function topicLabels(names) {
    return (Array.isArray(names) ? names : []).filter((t) => TOPICS[t]).map((t) => TOPICS[t].label).join(" · ");
}

export function topicData(data) {
    const files = Array.isArray(data.files) ? data.files.filter((f) => isObject(f) && typeof f.path === "string") : [];
    const read = isCount(data.files_read) ? data.files_read : files.filter((f) => f.read).length;
    const counts = isObject(data.counts) ? data.counts : {};
    const groups = TOPIC_GROUPS.map((group) => {
        const members = files.filter((f) => Array.isArray(f.topics) && f.topics.some((t) => group.topics.includes(t)));
        const topics = group.topics.map((name) => ({
            ...TOPICS[name], count: isCount(counts[name]) ? counts[name] : 0,
        }));
        const labels = topics.map((topic) => topic.label);
        topics.sort((a, b) => b.count - a.count);
        return { label: group.label, count: members.length, labels, topics };
    });
    const unclassified = Array.isArray(data.unclassified)
        ? data.unclassified.filter((u) => isObject(u) && typeof u.heading === "string" && isCount(u.count)) : [];
    return {
        groups, read, unclassified, incomplete: data.complete === false,
        withoutHeadings: isCount(data.without_headings) ? data.without_headings : 0,
        files: files.sort((a, b) => a.path.localeCompare(b.path)).map(topicFile),
    };
}

function topicFile(file) {
    const headings = Array.isArray(file.headings) ? file.headings : [];
    const summary = file.read === false ? "couldn't be read"
        : topicLabels(file.topics) || (headings.length ? "no topic found" : "no headings");
    const rows = headings.filter((h) => isObject(h) && typeof h.text === "string").map((heading) => {
        const labels = topicLabels(heading.topics);
        const found = !labels ? "no topic" : heading.inherited === true ? labels + " (from its section)" : labels;
        return { ...heading, found };
    });
    return { file, summary, headings: rows };
}
