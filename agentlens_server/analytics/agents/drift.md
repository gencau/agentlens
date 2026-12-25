# drift (drift.h, drift.cpp)

Detects duplicated instructions: context files in the same folder that tell different agents the same thing (AGENTS.md, CLAUDE.md, GEMINI.md, .cursorrules, .github/copilot-instructions.md). They drift when someone changes one of them and the others don't follow. `findDuplicateGroups` groups them by folder and, from their commit histories, measures how many changes each copy has missed.

## Design

- **Which files are duplicates (`duplicateFolder`).** Only Context files; personal files (CLAUDE.local.md) and plugin files are left out. ".claude/CLAUDE.md" and ".github/copilot-instructions.md" give instructions for the folder holding ".claude" or ".github", so they are grouped with the files next to that folder.
- **Roles (`DuplicateRole`, `roleOf`).** A symlink is a link, not a copy. A file of at most `POINTER_MAX_SIZE` (150) bytes is a pointer: too small to hold instructions, like "@AGENTS.md" or "See AGENTS.md". Only copies can drift.
- **Linked.** With fewer than two real copies (the rest are symlinks or pointers to them) there is nothing that can drift.
- **Identical beats history (`copiesAreIdentical`).** If all copies have the same git blob sha, nothing can be missing from any of them, whatever the commits say. An unknown blob sha means "can't tell", so the group is not called identical.
- **`behind` (`measureDrift`).** For each copy, the commits that changed another copy after this copy's last change. They are collected in a set so a commit that changed two of the other copies counts once. The group's `behind` is the maximum over its copies.
- **Status thresholds.** `DRIFTING_FROM` = 1 and `STALE_FROM` = 3 missed changes. UpdatedTogether means no copy missed a change since its own last change; their contents may still differ.
- **`complete`.** False if a file's history was not fetched or was cut off: `behind` may then be too low.
- **Symlink targets (`symlinkTargetFromRoot`)** are shown from the repo root ("docs/CLAUDE.md" -> "../AGENTS.md" is "AGENTS.md"). An absolute target, or one that leaves the repo, is kept as written.
- **Dates are compared as strings.** ISO 8601 dates in the same format ("2026-05-03T14:02:11Z") sort correctly as strings.

## Gotchas

- `measureDrift` keeps raw pointers (`DuplicateFile*`) into `group.files`. This is only safe because nothing is added to that vector while they are used; pushing to `group.files` inside `measureDrift` would invalidate them.
- Commits are assumed newest first: `lastChange` is `commits.front().date`.
