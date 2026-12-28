// Once the text contains "owner/", fetch that owner's repos once and put them in
// the <datalist>; the browser then filters them as the user keeps typing.

const SUGGEST_DELAY_MS = 300;   // wait for typing to pause before calling the server
const OWNER_PATTERN = /^[A-Za-z0-9-]{1,39}$/;

export function setupSuggestions(form, input, suggestions, hint) {
    let suggestedOwner = "";        // owner whose repos are currently in the datalist
    let suggestTimer = null;
    let suggestRequest = null;      // AbortController of the request in flight

    input.addEventListener("input", () => {
        // Typing again shows the suggestions that an analysis hid (see the submit handler).
        if (!input.hasAttribute("list")) input.setAttribute("list", suggestions.id);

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
}
