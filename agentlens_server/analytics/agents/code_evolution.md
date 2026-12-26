# code_evolution (code_evolution.h, code_evolution.cpp)

Answers "do configuration files change along with the code they describe?". Each config file gets a scope (the folder it applies to, subfolders included), and the module counts the code changes made in that scope after the config file last changed. `core/code_evolution_handler.cpp` fetches the folder commits and their file lists and calls `findCodeScopes`, `nonSourceFiles` and `countCodeChanges`; references.cpp reuses `scopeOf`.

## Design

- **Scope (`scopeOf`).** A config file applies to its folder, cut at the first hidden folder, because hidden folders (".claude", ".github", ...) hold settings for the folder they sit in. So "packages/web/CLAUDE.md" and "packages/web/.claude/rules/x.md" apply to packages/web, and "CLAUDE.md" and ".github/copilot-instructions.md" to the whole repository ("").
- **Only Source is a code change (`ChangeKind`, `kindOfChange`).** Docs and lockfiles change for reasons other than code evolving, and lockfiles are mostly updated by bots or package managers (people rarely edit them), so neither counts.
- **`kindOfChange` sees one path, not the repo.** `classifyConfig` can't recognise plugin files without the rest of the tree, but they are Markdown, so they fall into Doc and still don't count as code.
- **Symlinks are left out of `findCodeScopes`**: the file they point to has its own scope.
- **`hasSourceFiles`** exists so the caller can skip folders with only config files and docs: there is no code there to evolve with.
- **Commits without file lists (`nonSourceFiles`, `codeWithoutFiles`).** Each commit's file list costs a request, and code_evolution_handler.cpp caps those (`MAX_COMMIT_DETAILS`). If a folder commit changed none of the folder's non-source files (known from `nonSourceFiles` plus per-path histories), it must have changed source files, so the caller can mark it as a code change without fetching its files. Such commits count in `codeCommits`, but `sourceFiles` becomes nullopt because which files they changed is unknown.
- **Config files of the same folder share one folder history**, so `countCodeChanges` takes the folder's commits as input instead of fetching per config file.
- **`complete` vs `cutOff`.** If the folder history was truncated, that only matters when the fetched commits stop before the config file's last change (`reachesBack`): a file changed recently in a busy folder is still counted fully. `cutOff` marks the truncated case, which is final for this commit (fetching again won't add more), unlike other missing parts (commits whose files weren't fetched), which may fill in on a later request.
- **Dates are compared as strings.** All dates are ISO 8601 in the same format, so string order is time order.

## Gotchas

- `countCodeChanges` expects `folderCommits.commits` newest first, as GitHub lists them; the `reachesBack` check reads the last one as the oldest.
- `findCodeScopes` sorts with `stable_sort` by folder only, relying on the collection already being in path order within a folder.
