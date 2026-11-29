const form = document.getElementById("analyze-form");
const input = document.getElementById("repo");
const button = document.getElementById("analyze-button");
const results = document.getElementById("results");

form.addEventListener("submit", async (event) => {
    event.preventDefault();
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
