# store (store.h, store.cpp)

The on-disk cache of analysed repositories. `SnapshotStore` is the interface; `JsonSnapshotStore` saves each snapshot (config files and commit histories at one commit sha) as JSON files under a root folder, plus data shared by every snapshot of a repo. The request handlers in `handlers/`, `core/analyze.cpp` and `core/repo_tree.cpp` load from it before asking GitHub, and save what they fetched.

## Design

### Layout

The default root is `/tmp/agentlens`; tests pass a temp folder to the constructor.

```
<root>/
  .tmp/                          temp files for atomic writes (TEMP_SYNC_FOLDER)
  <owner>/<repo>/                "name" is owner/repo
    <filename>                   repo-wide JSON (saveRepoJson)
    trees/<treeSha>.json         relative directory listing shared across commits
    blobs/<blobSha>              file contents (saveBlob)
    commit-files/<sha>.json      files a commit changed (saveCommitFiles)
    <commitSha>/                 one snapshot
      configs.json               dates, fetch_complete, classification_version, configs
      commits.json               dates and per-file histories (only once fetched)
      tree.json                  the commit's files (getRepoTree in core/repo_tree.cpp)
      <other>.json               other per-snapshot results, e.g. code.json (saveJson)
```

- Blobs and commit files are stored per repo, not under a commit sha: a blob never changes and a commit never changes, so every snapshot of the repo shares them.
- `commits.json` only exists once commits were fetched for that snapshot. `load` returns the snapshot without commits if the file is missing or unreadable; that is still a valid snapshot.
- `readCommits` rejects a `commits.json` whose `committer_date` doesn't match the snapshot's, so a history file is only used with the configs it belongs to.
- `saveCommits` writes each file's status and `"complete"` flag (see `agents/commit.md` in `github/`).

### File versioning

- `configs.json` holds `classification_version` = `CLASSIFICATION_VERSION` (in `agentlens_core/agent_configs/config_types.h`). `isClassifiedByCurrentRules` compares it; snapshots saved before the field existed count as version 1. When it differs, `handleAnalyze` (`handlers/repo_handlers.cpp`) drops the cached snapshot and fetches and classifies the tree again. Bump `CLASSIFICATION_VERSION` whenever classification rules change.
- `FileCommits::from_json` handles old `commits.json` files that have `"complete"` but no `"status"`.

### Atomic writes (`jsonToFile`)

- Every save writes to a unique temp file (`mkstemp`, pattern `snapshot-XXXXXX`) in `<root>/.tmp`, then renames it over the target. A rename replaces the file in one step, so a reader never sees a half-written file and a crash never leaves a truncated one.
- The temp folder is under the store root so the rename stays on one filesystem (a rename across filesystems fails) and tests stay isolated. `.tmp` can't clash with a GitHub owner name, since owners can't start with a dot.
- On a failed write or rename the temp file is removed.
- `jsonToFile` writes any text, so `saveBlob` uses it too even though blobs aren't JSON.
- Concurrency beyond this (two requests writing the same sha at once) is not handled; the project is single-user for now.

### Reuse of earlier histories (`loadLatestWithCommits`)

- `latestShaWithFile` selects the newest candidate containing a requested file. The most recent snapshot with `commits.json` may have never run code evolution, so that handler searches for `code-folders.json` independently. The caller still needs to verify ancestry.
- Returns the snapshot of the repo with the newest committer date among those that have `commits.json`, excluding `exceptSha`. A new snapshot starts from its histories instead of fetching every file's history again (`reuseEarlierHistories` in `handlers/commits_handler.cpp`, which uses `getChangedFiles` to decide which ones are still valid).
- It walks the repo folder and only reads `configs.json` to compare dates; the commits of the winner are loaded at the end. Folders without `commits.json` are skipped, which also skips `blobs/` and `commit-files/`.

### Reading

- `readJsonObject` parses without exceptions and returns nullopt if the file can't be opened, isn't valid JSON, or isn't an object (a failed parse is `discarded`, which also isn't an object).
- `to_json(RepoSnapshot)` writes `getCommits()`, a `std::optional<CommitCollection>`: nlohmann/json writes `nullopt` as `null` and otherwise the collection, through its built-in `std::optional` support.

## Gotchas

- Adding a new folder directly under `<owner>/<repo>/` is fine for `loadLatestWithCommits` only as long as it never contains a `commits.json`.
- Don't write files with a plain `ofstream` to their final path; go through `jsonToFile`.
