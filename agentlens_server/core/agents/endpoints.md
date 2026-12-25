# endpoints (endpoints.h, endpoints.cpp)

The request handlers behind the server's `/api/*` routes. `main.cpp` checks the query parameters and calls one `handle*` function per route; each handler talks to GitHub (`github/`), runs the analytics (`analytics/`, `agentlens_core/`) and caches what it can through `JsonSnapshotStore` (`snapshot/store.h`). Every handler returns an `ApiResponse` holding a JSON body.

## Design

### Shared helpers

- `errorResponse` always replies with JSON (`{"error": message}`), never HTML or plain text. Error messages can contain the repository name the user typed, and a browser must never render that as markup.
- `saveConfigSnapshot` / `saveCommitsSnapshot` log failures instead of returning them: by the time they run, the GitHub requests have succeeded, so the user should still get the results even if the disk cache could not be written. Both still carry `TODO`s about folders that already exist.
- `isCommitSha` accepts only 40 lowercase hex digits. The `sha` query parameter becomes part of a folder path in the cache, so this check is what stops path tricks (`..`, `/`) from reaching the file system. `main.cpp` passes `sha` through unchecked and relies on this.
- `loadSnapshot`: with a `sha` (the commit the page analyzed, sent back from `/api/analyze`), it uses that commit's snapshot rather than the branch head, because the branch may have moved since and the page is showing that commit's files. Without a `sha` it asks GitHub for the branch head. It returns 404 if there is no snapshot (the user must analyze again); it never fetches the tree itself.
- `changedBetween`: the set of files changed between two commits of the same branch. A file that no commit between them changed has the same history (and the same last commit) at both, which is what makes reuse across commits possible. GitHub's compare API only lists files from the older commit to the newer one, so if the first call says "not an ancestor", it is asked again the other way round. It returns `nullopt` when the commits are on diverging lines (the branch was rewritten, e.g. force-pushed) or there are too many changes for GitHub to list; callers then start over instead of reusing.
- `getCommitFilesCached` / `loadCachedCommitFiles`: the files a commit changed are cached forever, since a commit never changes. A cache hit costs no GitHub request, which is why the `requests` counter only increases on a real fetch (the request limits below count real requests only).
- `readConfigText`: blob text is cached by blob sha forever, since a blob never changes. After the first GitHub failure, `failed` is set and later files are not requested (likely a rate limit), but files already in the cache are still read.
- `loadCachedResult`: a per-commit result (`code.json`, `refs.json`, `topics.json`) is reused only if it was saved with the current `*_VERSION`. A commit never changes, so the version is the only thing that can make a saved result out of date.
- Pattern used by every analysis handler: a `failed` flag ("GitHub stopped answering: keep what we have, don't ask again"), partial results are still returned with `"complete": false`, and the result is only saved to disk when a later request could not get further. Saving a partial result would freeze it.

### Version constants and limits

Each `*_VERSION` is written into its JSON file as `"version"`. Raise it whenever a change to the rules changes the results: files saved with another version are ignored by `loadCachedResult` and computed again. Code changes that don't change results don't need a bump.

- `CODE_EVOLUTION_VERSION` (code.json): raise when the rules for what counts as source, docs or a bot change.
  - 2: commits counted without fetching their files (the `codeWithoutFiles` shortcut).
  - 3: one entry per config file (instead of per folder).
- `REFERENCES_VERSION` (refs.json): raise when how references are found or checked changes.
  - 2: a Markdown link's text is no longer counted as a second reference.
- `TOPICS_VERSION` (topics.json): raise when the headings' word lists in `analytics/topics.cpp` change.
  - 2: word lists checked against the paper's hand labels (see `methods/topics-classifier-evaluation.md`).
- The snapshot's own classification version (`CLASSIFICATION_VERSION`, checked by `isClassifiedByCurrentRules`) lives in the store, not here.

Limits per request (a later request continues where the previous one stopped, using the caches):

- `MAX_NON_SOURCE_PATHS = 300`: the most docs/lockfiles/config files in a folder for which code evolution asks GitHub "which commits touched these". `getCommitsTouching` sends 15 paths per GraphQL query, so 300 is at most 20 queries. Above it, every commit's files are fetched instead.
- `MAX_COMMIT_DETAILS = 200`: commits whose file lists one code evolution request may fetch (one REST request each; cached ones are free).
- `MAX_HISTORY_PATHS = 400`: paths one references request may look up in the history. 15 per GraphQL query, about 3 seconds each on a big repository. Answers are kept across commits (`path-history.json`), so the next request does the rest.
- `MAX_RENAME_REQUESTS = 100`: commits whose files one references request may fetch to tell a rename from a deletion.
- `MAX_REFERENCE_FILE_SIZE = 256 KiB`: larger config files aren't read for references; files that large are rarely written by hand.
- `MAX_UNCLASSIFIED = 40`: how many unclassified headings `/api/topics` lists.

### Cache layout on disk

From `snapshot/store.h` (root is the store's folder, `<name>` is `owner/repo`):

- `<root>/<name>/<sha>/`: the snapshot of one commit (config files, commit histories) plus per-commit results `code.json`, `refs.json`, `topics.json` (`saveJson`/`loadJson`).
- `<root>/<name>/blobs/<blobSha>`: file texts, shared by every snapshot of the repo.
- `<root>/<name>/commit-files/<sha>.json`: `{"files": [{"filename", "status", "previous_filename"}]}` per commit, shared by every snapshot.
- `<root>/<name>/path-history.json`: repo-wide, `{"sha": <commit the answers hold at>, "paths": {"<path>": {"sha", "date"} or null}}`.

### /api/analyze (`handleAnalyze`)

- Looks up the branch head, then the snapshot for that sha. A snapshot classified by older rules (`isClassifiedByCurrentRules` false; e.g. who a file is written for may have changed) is treated as a miss: the tree is fetched and classified again. Its commit histories are kept by the store, so they are not lost.
- A snapshot made from a truncated tree (`getFetchComplete()` false) is also treated as a miss, so snapshots saved before truncated trees were listed folder by folder get their missing files. The tree then comes from `tree.json` if it was saved, so a repository too big to list doesn't cost GitHub requests on every visit.
- `reply["sha"]` is the analyzed commit; the page sends it back to the other endpoints so they all describe the same commit.

### /api/getcommits (`handleGetCommits`, `updateCommits`, `reuseEarlierHistories`)

- `updateCommits` starts from the snapshot's cached histories. Complete and truncated histories are final for a sha; interrupted ones and files never fetched are fetched again.
- A snapshot with no histories yet starts from the latest earlier snapshot that has them (`reuseEarlierHistories`): a config file unchanged between the two commits has the same history at both, so only the changed or new files are fetched. Interrupted histories are not reused. Nothing is copied if the branch was rewritten or GitHub can't list the changes.
- On the first GitHub failure it stops instead of trying the remaining files, because GitHub is likely to fail them too (e.g. a rate limit). Files without history are added as `Interrupted` with no commits, so the page shows them as incomplete and the next request fetches them again. An error reply is only returned when there is nothing at all to show.
- The snapshot is saved only if something was fetched or reused. When everything came from the cache, or the first retry failed, the cache is left as it is.
- The reply also carries `mirrors` and `introductions` (from `analytics/drift` and `analytics/introductions`).

### /api/codeevolution (`handleCodeEvolution`)

- Answers "how much code changed in a config file's folder since the config file last changed". The last change comes from the config file's history (`updateCommits`).
- Config files applying to a folder with no source file at all are left out (`no_source`): there is no code for them to evolve with. Deciding this needs the full tree, which the snapshot doesn't keep, so it comes from `getRepoTree` (saved per commit). If the tree can't be fetched or listed completely, a folder may have code we don't see, so every file is kept.
- Config files in the same folder share its commits: the folder's commits are fetched once, since the oldest of those files' last changes, and each file counts only the commits after its own (`countCodeChanges`).
- The main cost-saver: most commits change only source files. So the commits that touched the folder's non-source files (docs, lockfiles, config files) are asked first with GraphQL (`getCommitsTouching`); every other commit is a code change and counts without fetching its files (`codeWithoutFiles`). Only the remaining commits, or all commits when that question can't be asked (no tree, too many non-source files, a failed or incomplete answer), have their files fetched or read from the cache. Cached commit files are used first because they are free and give exact file counts.
- A non-source file changed more often than one GraphQL answer holds (e.g. a test fixture updated together with the code) comes back in `notFullyAnswered`; its commits are then listed page by page with `getFolderCommitsSince`. That listing leaves out bot commits, which is fine because bot commits never count anyway.
- Saving: not saved when a later request would get further: `MAX_COMMIT_DETAILS` reached (the commit files fetched so far are cached, so the next request continues), a failure, or an interrupted history. A folder cut off at GitHub's page limit is saved anyway, because the next request would stop at the same place.

### /api/references (`handleReferences`)

- Only Markdown config files are read (`hasReferences`: `.md`, `.mdc`, `.cursorrules`), since those are the ones whose text names paths for a reader. Symlinks are skipped because the file they point to is read on its own; files over `MAX_REFERENCE_FILE_SIZE` are skipped.
- The config files' histories are loaded so each file has a `last_change`, which tells whether it was edited after one of its references broke.
- Every reference is checked against the full tree. If the tree couldn't be listed completely, a missing file might just be cut off, so only "found" is trusted and anything else becomes `Unknown`.
- Two phases: first all files' references are checked against the tree and the broken ones' candidate paths (`lookedFor`) collected; then all those paths are looked up in history at once (`getLastCommits`), which batches the GraphQL queries.
- `loadPathHistory` reuses answers from earlier requests, even ones made at another commit of the branch: a path's last commit is the same at both commits unless a commit between them changed that path (for a folder, a file under it; see `isChanged`, which uses the sorted set to find files under `path/`). If the two commits can't be compared, it starts over. What GitHub answered is kept even after a failure.
- `fillBreakage` takes the newest commit that changed one of the candidate paths and fetches that commit's files to tell a rename (`renamedTo`, which also handles folder renames like `src/utils` -> `lib/utils`) from a deletion. If no candidate was ever on the branch, the path was never part of this repository (a file of another project, or one the build generates), so nothing broke: the reference becomes `Unknown`.
- A file's entry is complete only when its text was read and every broken reference has its breakage checked: when it broke is part of the answer. `refs.json` is saved only when everything is complete with no failure and no interrupted history; otherwise the next request looks up what is left (the path history keeps what was answered).

### /api/topics (`handleTopics`)

- Only context files written in Markdown (`hasTopics` = `ConfigType::Context` and `hasReferences`): CLAUDE.md, AGENTS.md, copilot-instructions.md, etc. are the files the topic categories were defined on. Symlinks are skipped, as for references.
- Snapshots saved before blob shas were stored get them from the tree, fetched at most once per request and only if needed (the same fallback exists in `/api/references` via `blobShas`).
- `unclassified` lists headings no word list matched, most frequent first, to show what the word lists miss.
- `topics.json` is saved only when every file was read; otherwise a later request reads the rest.

## Gotchas

- Changing what any analysis returns without raising its `*_VERSION` means users keep getting stale cached results from disk.
- Never save a partial result (`failed`, limit reached, interrupted history): `loadCachedResult` would return it forever for that commit.
- Never drop `isCommitSha` validation: `sha` goes straight into a cache path.
- `saveCommitsSnapshot` takes its `CommitCollection` by value and moves it; callers that still need the commits must pass a copy (as `updateCommits` does).
- Keep `errorResponse` JSON-only; switching it to HTML would let a typed repo name inject markup.
