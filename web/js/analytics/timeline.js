import { FULL_DATE } from "../shared/dates.js";
import { element, note, safeLink } from "../shared/dom.js";
import { isObject } from "../shared/formatting.js";
import { lazyPanel } from "../shared/panels.js";
import { typeColor, typeSwatch } from "../shared/types.js";

// Reads data.introductions from /api/getcommits, as written by
// agentlens_server/analytics/introductions.cpp, oldest first:
//   [{ type, path, sha, date, complete }]
// complete is false when some history of that type's files is missing: it may be older.
// The commits are fetched the first time the Timeline tab shows, once per analysis.

export function timelinePanel({ repo, branch, getCommits }) {
    return lazyPanel("introductions", "Loading commits for " + repo + "…", getCommits, (data) => {
        const list = Array.isArray(data.introductions) ? data.introductions : [];
        return introductionsContent(list, repo, branch);
    });
}

// The timeline: one row per type, oldest first, with a bar from the day it was introduced
// to today. Each date links to its commit.
function introductionsContent(list, repo, branch) {
    const known = list.filter((i) => isObject(i) && typeof i.type === "string" && !isNaN(new Date(i.date)));
    if (known.length === 0) return [note("No commits found for the configuration files.")];

    const content = [timelineChart(known, repo)];
    if (known.some((i) => i.complete === false)) {
        content.push(note("Some history was cut off: a dashed line means the type may be older than shown."));
    }
    content.push(note("The oldest commit of each type's files on " + (branch || "the default branch") +
                      ". Only files that are there today count; renamed or deleted files are not followed."));
    return content;
}

// Rows of [type] [date] [bar to today], over a time axis from the first introduction to
// today. The bars are HTML, placed in percent of the axis, so they follow the card's width.
function timelineChart(list, repo) {
    const start = new Date(list[0].date).getTime();
    const end = Math.max(Date.now(), start + 86400000);   // at least a day wide
    const at = (time) => ((time - start) / (end - start)) * 100 + "%";
    const ticks = timeTicks(start, end);

    const chart = document.createElement("ol");
    chart.className = "timeline";
    chart.setAttribute("aria-label", "When each configuration type was introduced");
    for (const intro of list) {
        const date = new Date(intro.date);
        const row = document.createElement("li");
        row.className = "timeline-row";
        row.title = intro.type + ": first commit " + FULL_DATE.format(date) + ", " + intro.path;

        const label = element("span", "", "timeline-type");
        label.append(typeSwatch(intro.type), intro.type);

        const track = element("span", "", "timeline-track");
        track.setAttribute("aria-hidden", "true");   // the date beside it says the same
        for (const tick of ticks) {
            const line = element("span", "", "timeline-grid");
            line.style.left = at(tick.time);
            track.appendChild(line);
        }
        if (intro.complete === false) {
            // Cut-off history: it may have started anywhere before the bar.
            const maybe = element("span", "", "timeline-maybe");
            maybe.style.right = "calc(100% - " + at(date.getTime()) + ")";
            maybe.style.borderColor = typeColor(intro.type);
            track.appendChild(maybe);
        }
        const bar = element("span", "", "timeline-bar");
        bar.style.left = at(date.getTime());
        bar.style.background = typeColor(intro.type);
        track.appendChild(bar);

        row.append(label, commitLink(repo, intro, introDate(intro)), track);
        chart.appendChild(row);
    }

    // The axis: tick labels under the tracks, and "Today" at the right end.
    const axis = document.createElement("li");
    axis.className = "timeline-row timeline-axis";
    axis.setAttribute("aria-hidden", "true");
    const labels = element("span", "", "timeline-track");
    for (const tick of ticks) {
        const text = element("span", tick.label, "timeline-tick");
        text.style.left = at(tick.time);
        labels.appendChild(text);
    }
    labels.appendChild(element("span", "Today", "timeline-tick timeline-today"));
    axis.append(element("span", ""), element("span", ""), labels);
    chart.appendChild(axis);
    return chart;
}

// Up to about 6 ticks between start and end: on each January 1st when the range is long,
// otherwise on the 1st of every 1, 2, 3 or 6 months. Ticks too close to "Today" are dropped.
function timeTicks(start, end) {
    const months = (end - start) / (30.44 * 86400000);
    const step = months > 30 ? 12 : [1, 2, 3, 6].find((m) => months / m <= 6) || 12;
    const first = new Date(start);
    let year = first.getUTCFullYear();
    let month = first.getUTCMonth() + 1;   // the next 1st of a month
    if (step === 12) { year += 1; month = 0; }
    else month = Math.ceil(month / step) * step;

    const ticks = [];
    for (let time = Date.UTC(year, month, 1); time < end; time = Date.UTC(year, month += step, 1)) {
        if ((end - time) / (end - start) < 0.08) break;   // leave room for "Today"
        const date = new Date(time);
        const label = step === 12 || date.getUTCMonth() === 0
            ? String(date.getUTCFullYear())
            : MONTH.format(date);
        ticks.push({ time, label });
    }
    return ticks;
}

const MONTH = new Intl.DateTimeFormat(undefined, { month: "short", timeZone: "UTC" });

// "Mar 2, 2025", or "by May 11, 2026" when its history was cut off: it may be older.
function introDate(intro) {
    return (intro.complete === false ? "by " : "") + FULL_DATE.format(new Date(intro.date));
}

function commitLink(repo, intro, text) {
    const url = "https://github.com/" + repo + "/commit/" + encodeURIComponent(intro.sha || "");
    const link = safeLink(intro.sha ? url : "", text, "intro-date");
    if (intro.sha) link.title = "Commit " + intro.sha.slice(0, 7);
    return link;
}
