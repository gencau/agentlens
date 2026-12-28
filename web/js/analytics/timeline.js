import { element, note, safeLink } from "../shared/dom.js";
import { lazyPanel } from "../shared/panels.js";
import { typeColor, typeSwatch } from "../shared/types.js";
import { timelineData } from "./timeline-data.js";

/** @param {ReturnType<typeof import("../shared/api.js").analysisApi>} api */
export function timelinePanel({ repo, branch, getCommits }) {
    return lazyPanel("introductions", "Loading commits for " + repo + "…", getCommits,
        (data) => introductionsContent(timelineData(data), repo, branch));
}

function introductionsContent(timeline, repo, branch) {
    if (!timeline.rows.length) return [note("No commits found for the configuration files.")];

    /** @type {HTMLElement[]} */
    const content = [timelineChart(timeline, repo)];
    if (timeline.incomplete) {
        content.push(note("Some history was cut off: a dashed line means the type may be older than shown."));
    }
    content.push(note("The oldest commit of each type's files on " + (branch || "the default branch") +
                      ". Only files that are there today count; renamed or deleted files are not followed."));
    return content;
}

// One row per type and an axis shared by all rows.
/** @param {ReturnType<typeof timelineData>} timeline */
function timelineChart({ rows, ticks }, repo) {
    const chart = document.createElement("ol");
    chart.className = "timeline";
    chart.setAttribute("aria-label", "When each configuration type was introduced");
    for (const intro of rows) {
        const row = document.createElement("li");
        row.className = "timeline-row";
        row.title = intro.type + ": first commit " + intro.date + ", " + intro.path;

        const label = element("span", "", "timeline-type");
        label.append(typeSwatch(intro.type), intro.type);

        const track = element("span", "", "timeline-track");
        track.setAttribute("aria-hidden", "true");   // the date beside it says the same
        for (const tick of ticks) {
            const line = element("span", "", "timeline-grid");
            line.style.left = tick.position + "%";
            track.appendChild(line);
        }
        if (intro.incomplete) {
            // Cut-off history: it may have started anywhere before the bar.
            const maybe = element("span", "", "timeline-maybe");
            maybe.style.right = "calc(100% - " + intro.position + "%)";
            maybe.style.borderColor = typeColor(intro.type);
            track.appendChild(maybe);
        }
        const bar = element("span", "", "timeline-bar");
        bar.style.left = intro.position + "%";
        bar.style.background = typeColor(intro.type);
        track.appendChild(bar);

        row.append(label, commitLink(repo, intro), track);
        chart.appendChild(row);
    }

    // The axis: tick labels under the tracks, and "Today" at the right end.
    const axis = document.createElement("li");
    axis.className = "timeline-row timeline-axis";
    axis.setAttribute("aria-hidden", "true");
    const labels = element("span", "", "timeline-track");
    for (const tick of ticks) {
        const text = element("span", tick.label, "timeline-tick");
        text.style.left = tick.position + "%";
        labels.appendChild(text);
    }
    labels.appendChild(element("span", "Today", "timeline-tick timeline-today"));
    axis.append(element("span", ""), element("span", ""), labels);
    chart.appendChild(axis);
    return chart;
}

function commitLink(repo, intro) {
    const text = (intro.incomplete ? "by " : "") + intro.date;
    const url = "https://github.com/" + repo + "/commit/" + encodeURIComponent(intro.sha || "");
    const link = safeLink(intro.sha ? url : "", text, "intro-date");
    if (intro.sha) link.title = "Commit " + intro.sha.slice(0, 7);
    return link;
}
