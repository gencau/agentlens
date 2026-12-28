const DAY_MS = 24 * 60 * 60 * 1000;
export const UNIT_NAMES = { day: "Day", week: "Week", month: "Month" };
const SHORT_DATE = new Intl.DateTimeFormat(undefined, { month: "short", day: "numeric", timeZone: "UTC" });
export const FULL_DATE = new Intl.DateTimeFormat(undefined, { year: "numeric", month: "short", day: "numeric", timeZone: "UTC" });
const SHORT_MONTH = new Intl.DateTimeFormat(undefined, { year: "2-digit", month: "short", timeZone: "UTC" });
const FULL_MONTH = new Intl.DateTimeFormat(undefined, { year: "numeric", month: "long", timeZone: "UTC" });

// "Mar 2, 2025" from an ISO 8601 date, "an unknown date" if there is none.
export function dateText(iso) {
    const date = new Date(iso);
    return iso && Number.isFinite(date.getTime()) ? FULL_DATE.format(date) : "an unknown date";
}

/** @typedef {{ date: Date, paths: string[] }} CommitActivity */

// Commits per day, week or month (whichever gives a readable number of points),
// from the first commit up to today. Periods without commits are kept as 0, so the
// line drops to zero instead of jumping over them. Each period also counts commits
// per file (files: path -> count) for the activity grid and a selected file's line.
// from (a time in ms), if given, is where the periods start instead of the first commit.
/**
 * @param {CommitActivity[]} commits
 * @param {number} [from]
 */
export function commitPeriods(commits, from, now = Date.now()) {
    let first = from ?? Infinity;
    let end = now;
    for (const commit of commits) {
        const time = commit.date.getTime();
        if (from === undefined) first = Math.min(first, time);
        end = Math.max(end, time);
    }
    const days = (end - first) / DAY_MS;
    const unit = days <= 45 ? "day" : days <= 400 ? "week" : "month";

    const last = periodStart(new Date(end), unit);
    let start = periodStart(new Date(first), unit);
    if (start.getTime() === last.getTime()) start = addPeriods(start, unit, -1);   // a line needs two points

    const periods = [];
    const byStart = new Map();
    for (let d = start; d <= last; d = addPeriods(d, unit, 1)) {
        const period = { start: d, commits: 0, changes: 0, files: new Map() };
        periods.push(period);
        byStart.set(d.getTime(), period);
    }
    for (const commit of commits) {
        const period = byStart.get(periodStart(commit.date, unit).getTime());
        period.commits++;
        period.changes += commit.paths.length;
        for (const path of commit.paths) period.files.set(path, (period.files.get(path) || 0) + 1);
    }
    return { unit, periods };
}

// Midnight UTC at the start of the date's day, week (Monday) or month.
function periodStart(date, unit) {
    const d = new Date(Date.UTC(date.getUTCFullYear(), date.getUTCMonth(), date.getUTCDate()));
    if (unit === "week") d.setUTCDate(d.getUTCDate() - ((d.getUTCDay() + 6) % 7));
    if (unit === "month") d.setUTCDate(1);
    return d;
}

function addPeriods(date, unit, n) {
    const d = new Date(date);
    if (unit === "month") d.setUTCMonth(d.getUTCMonth() + n);
    else d.setUTCDate(d.getUTCDate() + n * (unit === "week" ? 7 : 1));
    return d;
}

// "Week of Jul 7, 2026", "Jul 7, 2026" or "July 2026".
export function periodLabel(start, unit, withWeekOf = true) {
    if (unit === "month") return FULL_MONTH.format(start);
    return (unit === "week" && withWeekOf ? "Week of " : "") + FULL_DATE.format(start);
}

export function tickLabel(start, unit) {
    return unit === "month" ? SHORT_MONTH.format(start) : SHORT_DATE.format(start);
}
