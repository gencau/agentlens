const form = document.getElementById("analyze-form");
const input = document.getElementById("repo");
const button = document.getElementById("analyze-button");
const results = document.getElementById("results");
const suggestions = document.getElementById("repo-suggestions");
const hint = document.getElementById("repo-hint");

// ---- Repo suggestions -------------------------------------------------------
// Once the text contains "owner/", fetch that owner's repos once and put them in
// the <datalist>; the browser then filters them as the user keeps typing.

const SUGGEST_DELAY_MS = 300;   // wait for typing to pause before calling the server
const OWNER_PATTERN = /^[A-Za-z0-9-]{1,39}$/;

let suggestedOwner = "";        // owner whose repos are currently in the datalist
let suggestTimer = null;
let suggestRequest = null;      // AbortController of the request in flight

input.addEventListener("input", () => {
    const text = input.value.trim();
    const slash = text.indexOf("/");
    const owner = slash > 0 ? text.slice(0, slash) : "";

    // Same owner as the list we already have: nothing to fetch.
    if (owner && owner.toLowerCase() === suggestedOwner.toLowerCase()) return;

    clearTimeout(suggestTimer);
    if (suggestRequest) suggestRequest.abort();
    clearSuggestions();

    if (!owner) return;
    if (!OWNER_PATTERN.test(owner)) {
        showHint("“" + owner + "” is not a valid GitHub owner name.", true);
        return;
    }

    suggestTimer = setTimeout(() => loadSuggestions(owner), SUGGEST_DELAY_MS);
});

// Picking a suggestion starts the analysis right away.
// There is no dedicated "option selected" event for <datalist>, so we look at how
// the text changed: picking an option replaces the whole value in one go (inputType
// "insertReplacementText", or a plain Event without inputType in some browsers),
// while typing gives "insertText". Checking both the input type and an exact match
// avoids starting an analysis when someone types "owner/repo" on their way to
// "owner/repo-longer".
input.addEventListener("input", (event) => {
    const replacedWhole = !event.inputType || event.inputType === "insertReplacementText";
    if (!replacedWhole) return;

    const value = input.value.trim();
    const isSuggestion = [...suggestions.options].some((option) => option.value === value);
    if (isSuggestion && input.checkValidity()) {
        form.requestSubmit();
    }
});

async function loadSuggestions(owner) {
    const request = new AbortController();
    suggestRequest = request;
    showHint("Loading repositories for " + owner + "…");

    try {
        const response = await fetch("/api/repos?owner=" + encodeURIComponent(owner),
                                     { signal: request.signal });
        let data = null;
        try { data = await response.json(); } catch { /* not JSON */ }

        if (!response.ok) {
            const message = response.status === 404
                ? "No GitHub user or organization named “" + owner + "”."
                : (data && data.error) || ("Could not load repositories (HTTP " + response.status + ").");
            showHint(message, true);
            return;
        }

        const repos = (data && data.repos) || [];
        suggestions.replaceChildren(...repos.map((name) => {
            const option = document.createElement("option");
            option.value = owner + "/" + name;
            return option;
        }));
        suggestedOwner = owner;

        if (repos.length === 0) {
            showHint(owner + " has no public repositories.");
        } else if (data.complete === false) {
            showHint("Suggesting " + owner + "’s " + repos.length +
                     " most recently active repositories. Others can still be typed in full.");
        } else {
            showHint("");
        }
    } catch (err) {
        if (err.name !== "AbortError") {
            showHint("Could not load repositories (" + err.message + ").", true);
        }
    } finally {
        if (suggestRequest === request) suggestRequest = null;
    }
}

function clearSuggestions() {
    suggestedOwner = "";
    suggestions.replaceChildren();
    showHint("");
}

function showHint(message, isError = false) {
    hint.textContent = message;
    hint.className = isError ? "hint error" : "hint";
}

// ---- Analysis ---------------------------------------------------------------

form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (button.disabled) return;  // an analysis is already running
    const repo = input.value.trim();

    button.disabled = true;
    showMessage("Analyzing " + repo + "…");

    try {
        const response = await fetch("/api/analyze?repo=" + encodeURIComponent(repo));
        const text = await response.text();

        // Success and 400 errors are JSON; GitHub errors are plain text.
        let data = null;
        try { data = JSON.parse(text); } catch { /* not JSON */ }

        if (!response.ok) {
            showError((data && data.error) || text || ("HTTP " + response.status));
        } else if (!data) {
            showError("The server returned an unexpected response.");
        } else {
            showResults(data);
        }
    } catch (err) {
        showError("Could not reach the AgentLens server (" + err.message + ").");
    } finally {
        button.disabled = false;
    }
});

function showMessage(message) {
    results.className = "";
    results.replaceChildren(element("p", message, "placeholder"));
}

function showError(message) {
    results.className = "error";
    results.replaceChildren(element("p", message));
}

function showResults(data) {
    results.className = "";

    const summary = document.createElement("dl");
    summary.className = "summary";
    addRow(summary, "Repository", data.repository);
    addRow(summary, "Branch", data.branch);
    addRow(summary, "Config files", String(data.count ?? 0));
    if (data.complete === false) {
        addRow(summary, "Note", "GitHub truncated the file tree, so some files may be missing.");
    }

    const children = [summary];
    const files = data.files || [];
    if (files.length === 0) {
        children.push(element("p", "No agent configuration files found.", "placeholder"));
    } else {
        const list = document.createElement("ul");
        list.className = "files";
        for (const file of files) {
            list.appendChild(element("li", file));
        }
        children.push(list);
    }
    results.replaceChildren(...children);
}

function addRow(list, label, value) {
    list.appendChild(element("dt", label));
    list.appendChild(element("dd", value ?? ""));
}

// textContent (not innerHTML) so repo and file names are never interpreted as HTML.
function element(tag, text, className) {
    const el = document.createElement(tag);
    el.textContent = text;
    if (className) el.className = className;
    return el;
}
