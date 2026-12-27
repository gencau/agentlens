# commits_handler (commits_handler.h, commits_handler.cpp)

The handler of `/api/getcommits` (the commit history of each config file, plus mirrors and introductions), and the commit helpers the other handlers use: `updateCommits` (each config file's history, for its last change), `changedBetween`, `hasInterrupted` and the commit-files cache (`getCommitFilesCached`, `loadCachedCommitFiles`).

## Design

- `changedBetween`: the set of files changed between two commits of the same branch. A file that no commit between them changed has the same history (and the same last commit) at both, which is what makes reuse across commits possible. GitHub's compare API only lists files from the older commit to the newer one, so if the first call says "not an ancestor", it is asked again the other way round. It returns `nullopt` when the commits are on diverging lines (the branch was rewritten, e.g. force-pushed) or there are too many changes for GitHub to list; callers then start over instead of reusing.
- `getCommitFilesCached` / `loadCachedCommitFiles`: the files a commit changed are cached forever, since a commit never changes. A cache hit costs no GitHub request, which is why the `requests` counter only increases on a real fetch (the request limits below count real requests only).
- Code evolution also uses the commit-file cache to check which folders changed between snapshots. Treat a malformed entry as a cache miss so an unreadable path cannot disappear from that check.
- `getCommitFilesCached` reports a failed disk write to code co-evolution. The current request can still use the data, but automatically requesting the next batch would spend quota fetching the same files again. Locally blocked requests never count against the batch limit.
- `saveCommitsSnapshot` logs failures instead of returning them: by the time it runs, the GitHub requests have succeeded, so the user should still get the results even if the disk cache could not be written. It still carries a `TODO` about folders that already exist.

### /api/getcommits (`handleGetCommits`, `updateCommits`, `reuseEarlierHistories`)

- `updateCommits` starts from the snapshot's cached histories. Complete and truncated histories are final for a sha; interrupted ones and files never fetched are fetched again.
- A snapshot with no histories yet starts from the latest earlier snapshot that has them (`reuseEarlierHistories`): a config file unchanged between the two commits has the same history at both, so only the changed or new files are fetched. Interrupted histories are not reused. Nothing is copied if the branch was rewritten or GitHub can't list the changes.
- After cache reuse, `updateCommits` collects pending paths and asks `getConfigHistories` to fill as many as possible in batches. It checks `needsFetching` again before each REST fetch. For a long history it starts REST at page one so pagination stays within one API and the existing 500-commit cap still applies. The log counts paths by API and times both fetch steps together, excluding cache reuse and saving.
- On the first REST failure it stops instead of trying the remaining files, because GitHub is likely to fail them too (e.g. a rate limit). Files without history are added as `Interrupted` with no commits, so the page shows them as incomplete and the next request fetches them again. An error reply is only returned when there is nothing at all to show.
- The snapshot is saved only if something was fetched or reused. When everything came from the cache or all retries failed, the cache is left as it is.
- The reply also carries `mirrors` and `introductions` (from `analytics/drift` and `analytics/introductions`).

## Gotchas

- `saveCommitsSnapshot` takes its `CommitCollection` by value and moves it; callers that still need the commits must pass a copy (as `updateCommits` does).
