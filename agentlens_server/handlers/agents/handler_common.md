# handler_common (handler_common.h, handler_common.cpp)

What every request handler uses: `ApiResponse` and the reply helpers, loading the snapshot of the commit a request is about, results saved before (`loadCachedResult`) and config file texts (`readConfigText`). See `endpoints.md` for the list of handler modules.

## Design

- `errorResponse` always replies with JSON (`{"error": message}`), never HTML or plain text. Error messages can contain the repository name the user typed, and a browser must never render that as markup.
- `isCommitSha` accepts only 40 lowercase hex digits. The `sha` query parameter becomes part of a folder path in the cache, so this check is what stops path tricks (`..`, `/`) from reaching the file system. `main.cpp` passes `sha` through unchecked and relies on this.
- `loadSnapshot`: with a `sha` (the commit the page analyzed, sent back from `/api/analyze`), it uses that commit's snapshot rather than the branch head, because the branch may have moved since and the page is showing that commit's files. Without a `sha` it asks GitHub for the branch head. It returns 404 if there is no snapshot (the user must analyze again); it never fetches the tree itself.
- `readConfigText`: blob text is cached by blob sha forever, since a blob never changes. After the first GitHub failure, `failed` is set and later files are not requested (likely a rate limit), but files already in the cache are still read.
- `loadCachedResult`: a per-commit result (`code.json`, `refs.json`, `topics.json`, `permissions.json`) is reused only if it was saved with the current `*_VERSION`. A commit never changes, so the version is the only thing that can make a saved result out of date.
- Pattern used by every analysis handler: a `failed` flag ("GitHub stopped answering: keep what we have, don't ask again"), partial results are still returned with `"complete": false`, and the result is only saved to disk when a later request could not get further. Saving a partial result would freeze it.
- `newSnapshot` is shared by `saveConfigSnapshot` (repo_handlers) and `saveCommitsSnapshot` (commits_handler).

### Version constants

Each `*_VERSION` is written into its JSON file as `"version"`. Raise it whenever a change to the rules changes the results: files saved with another version are ignored by `loadCachedResult` and computed again. Code changes that don't change results don't need a bump.

- `CODE_EVOLUTION_VERSION` (code.json) is in `code_evolution_handler.cpp`, `REFERENCES_VERSION` (refs.json) in `references_handler.cpp`, `TOPICS_VERSION` (topics.json) in `topics_handler.cpp`, `PERMISSIONS_VERSION` (permissions.json) in `permissions_handler.cpp`. Each module's notes keep its version history.
- The snapshot's own classification version (`CLASSIFICATION_VERSION`, checked by `isClassifiedByCurrentRules`) lives in the store, not here.

Each handler's limits per request are in its own module; a later request continues where the previous one stopped, using the caches.

### Cache layout on disk

From `snapshot/store.h` (root is the store's folder, `<name>` is `owner/repo`):

- `<root>/<name>/<sha>/`: the snapshot of one commit (config files, commit histories) plus per-commit results `code.json`, `refs.json`, `topics.json`, `permissions.json` (`saveJson`/`loadJson`), and `code-folders.json` for reusable folder histories and query answers. The optional `scopes` object allows repeat requests at the same commit to skip the tree scan. Folder histories remain useful across snapshots even after `code.json` is saved.
- `<root>/<name>/blobs/<blobSha>`: file texts, shared by every snapshot of the repo.
- `<root>/<name>/commit-files/<sha>.json`: `{"files": [{"filename", "status", "previous_filename"}]}` per commit, shared by every snapshot.
- `<root>/<name>/path-history.json`: repo-wide, `{"sha": <commit the answers hold at>, "paths": {"<path>": {"sha", "date"} or null}}`.

## Gotchas

- Changing what any analysis returns without raising its `*_VERSION` means users keep getting stale cached results from disk.
- Never save a partial result (`failed`, limit reached, interrupted history): `loadCachedResult` would return it forever for that commit.
- Never drop `isCommitSha` validation: `sha` goes straight into a cache path.
- Keep `errorResponse` JSON-only; switching it to HTML would let a typed repo name inject markup.
