// GETs a JSON reply. Throws an Error with a message fit for display on failure.
export async function getJson(url, signal) {
    let response;
    try {
        response = await fetch(url, { signal });
    } catch (err) {
        throw new Error("Could not reach the AgentLens server (" + err.message + ").");
    }
    const text = await response.text();

    // The API answers in JSON ({"error": ...} on failure); fall back to the raw
    // text in case something in between (a proxy, a crash) returns something else.
    let data;
    let isJson = true;
    try { data = JSON.parse(text); } catch { isJson = false; }

    if (!response.ok) {
        throw new Error((isJson && data && data.error) || text || ("HTTP " + response.status));
    }
    if (!isJson) throw new Error("The server returned an unexpected response.");
    return data;
}

/**
 * @typedef {{ sha: string, date: string }} Commit
 * @typedef {{ commits: Commit[], complete: boolean, status: "complete" | "truncated" | "interrupted" }} FileHistory
 * @typedef {Commit & { type: string, path: string, complete: boolean }} Introduction
 * @typedef {{ files: Record<string, FileHistory>, introductions: Introduction[], complete: boolean,
 *             mirrors: import("../maintenance/mirrors.js").MirrorGroup[] }} CommitResponse
 */

// Requests for one version of the displayed file list.
export function analysisApi(data) {
    const repo = data.repository || "";
    const sha = typeof data.sha === "string" ? data.sha : "";
    const query = "repo=" + encodeURIComponent(repo) + (sha ? "&sha=" + encodeURIComponent(sha) : "");
    let pending = null;

    // Timeline and Maintenance share a pending commit request.
    /** @returns {Promise<CommitResponse>} */
    function getCommits() {
        if (!pending) {
            pending = getJson("/api/getcommits?" + query).finally(() => {
                pending = null;
            });
        }
        return pending;
    }

    return { repo, sha, query, branch: data.branch, partial: data.complete === false, getCommits };
}
