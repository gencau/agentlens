# references_handler (references_handler.h, references_handler.cpp)

The handler of `/api/references`. `analytics/references` finds and checks each reference against the tree; this module reads the config files, looks up in the history when a broken reference broke, and caches the answers.

## Design

- Only Markdown config files are read (`hasReferences`: `.md`, `.mdc`, `.cursorrules`), since those are the ones whose text names paths for a reader. Symlinks are skipped because the file they point to is read on its own; files over `MAX_REFERENCE_FILE_SIZE` are skipped.
- The config files' histories are loaded so each file has a `last_change`, which tells whether it was edited after one of its references broke.
- Every reference is checked against the full tree. If the tree couldn't be listed completely, a missing file might just be cut off, so only "found" is trusted and anything else becomes `Unknown`.
- Two phases: first all files' references are checked against the tree and the broken ones' candidate paths (`lookedFor`) collected; then all those paths are looked up in history at once (`getLastCommits`), which batches the GraphQL queries.
- `loadPathHistory` reuses answers from earlier requests, even ones made at another commit of the branch: a path's last commit is the same at both commits unless a commit between them changed that path (for a folder, a file under it; see `isChanged`, which uses the sorted set to find files under `path/`). If the two commits can't be compared, it starts over. What GitHub answered is kept even after a failure.
- `fillBreakage` takes the newest commit that changed one of the candidate paths and fetches that commit's files to tell a rename (`renamedTo`, which also handles folder renames like `src/utils` -> `lib/utils`) from a deletion. If no candidate was ever on the branch, the path was never part of this repository (a file of another project, or one the build generates), so nothing broke: the reference becomes `Unknown`.
- A file's entry is complete only when its text was read and every broken reference has its breakage checked: when it broke is part of the answer. `refs.json` is saved only when everything is complete with no failure and no interrupted history; otherwise the next request looks up what is left (the path history keeps what was answered).

### Version and limits

- `REFERENCES_VERSION` (refs.json): raise when how references are found or checked changes.
  - 2: a Markdown link's text is no longer counted as a second reference.
  - 3: require a complete configuration snapshot as well as a complete tree. A background scan can finish the tree while this request is reading histories from the preview.
- `MAX_HISTORY_PATHS = 400`: paths one references request may look up in the history. 15 per GraphQL query, about 3 seconds each on a big repository. Answers are kept across commits (`path-history.json`), so the next request does the rest.
- `MAX_RENAME_REQUESTS = 100`: commits whose files one references request may fetch to tell a rename from a deletion.
- `MAX_REFERENCE_FILE_SIZE = 256 KiB`: larger config files aren't read for references; files that large are rarely written by hand.
