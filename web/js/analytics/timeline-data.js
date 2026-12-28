import { FULL_DATE } from "../shared/dates.js";
import { isObject } from "../shared/formatting.js";

/**
 * Introductions arrive oldest first. An incomplete history may have an earlier introduction.
 * @param {Pick<import("../shared/api.js").CommitResponse, "introductions">} data
 */
export function timelineData(data, now = Date.now()) {
    const list = Array.isArray(data.introductions) ? data.introductions : [];
    /** @type {{ intro: import("../shared/api.js").Introduction, time: number }[]} */
    const entries = [];
    for (const intro of list) {
        if (!isObject(intro) || typeof intro.type !== "string") continue;
        const time = new Date(intro.date).getTime();
        if (Number.isFinite(time)) entries.push({ intro, time });
    }
    if (!entries.length) return { rows: [], ticks: [], incomplete: false };

    const start = entries[0].time;
    const end = Math.max(now, start + 86400000);
    const position = (time) => (time - start) / (end - start) * 100;
    const rows = entries.map(({ intro, time }) => ({
        type: intro.type, path: intro.path, sha: intro.sha,
        date: FULL_DATE.format(time), incomplete: intro.complete === false, position: position(time),
    }));
    const ticks = timeTicks(start, end).map(({ time, label }) => ({ position: position(time), label }));
    return { rows, ticks, incomplete: rows.some((row) => row.incomplete) };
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
