import { createAnalyzer } from "./analysis.js";
import { setupSuggestions } from "./suggestions.js";

const form = document.getElementById("analyze-form");
const input = /** @type {HTMLInputElement} */ (document.getElementById("repo"));
const button = /** @type {HTMLButtonElement} */ (document.getElementById("analyze-button"));
const results = document.getElementById("results");
const suggestions = document.getElementById("repo-suggestions");
const hint = document.getElementById("repo-hint");

const analyze = createAnalyzer(results);
setupSuggestions(form, input, suggestions, hint);

form.addEventListener("submit", async (event) => {
    event.preventDefault();
    if (button.disabled) return;  // an analysis is already running
    const repo = input.value.trim();

    // A suggestion list still loading keeps loading, but it must not pop open over the
    // results: the field is unlinked from it until the user types again.
    input.removeAttribute("list");
    button.disabled = true;
    try {
        await analyze(repo);
    } finally {
        button.disabled = false;
    }
});
