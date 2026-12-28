# code-evolution.js

- **Code evolution batches.** Wait for the main tree scan to finish. After the tab opens, request one batch at a time for that commit, render partial counts, and show how many distinct commits still need details. Other tabs remain usable. A smaller remaining count and an explicit `progress.more` are required to keep going. A history cutoff can be final even if `complete` is false. Stop, a new analysis or closing Maintenance cancels the current scan. Resume uses the same commit and the server cache. After a quota pause, wait until `retry_at` before enabling Resume. Leave the choice to resume with the user so a parked tab cannot spend a fresh quota window.
- **Code evolution activity.** Keep the animated agent beside the timer and Stop button across batches so updating the progress text does not restart the animation. Pausing replaces the row with the reason and Resume button.
- **Code evolution groups by scope, not folder.** A rule with globs gets its own block, titled with its globs ("Files that apply to `src/api/**`"), because its count differs from the folder's other files. Files share a block when folder and globs are the same, so mirrored rules (same globs in Cursor and Copilot) stay together.
- **Code evolution lists the files it doesn't compare.** The server only compares context files and rules with the code (see `agentlens_server/analytics/agents/code_evolution.md`) and returns the others in `not_compared`. The tab shows them in a closed list at the end, also when nothing could be compared, so a repository with only commands or skills doesn't look like it has no configuration at all.

Each panel owns one scan controller. Keeping it while paused prevents another tab selection from spending quota. Only Resume starts a fresh controller. Disposing the panel also clears a pending cooldown timer.

Partial and final responses both use `codeEvolutionData` in `code-evolution-data.js`. The panel retains the progress controls while rendering the updated groups.

Show the file with the largest count alongside the most recently edited file when their counts differ. Dates, commit counts and source file totals in the summary refer to the same observation window. Keep truncation and pending work visible even when they affect a different file in the scope.
