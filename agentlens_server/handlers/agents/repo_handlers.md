# repo_handlers (repo_handlers.h, repo_handlers.cpp)

The handlers of `/api/health`, `/api/repos` (an owner's repositories, for the suggestions while typing) and `/api/analyze` (the config files of a repository's default branch, with their analytics).

## Design

- `saveConfigSnapshot` logs failures instead of returning them: by the time it runs, the GitHub requests have succeeded, so the user should still get the results even if the disk cache could not be written. It still carries a `TODO` about folders that already exist.

### /api/analyze (`handleAnalyze`)

- Looks up the branch head, then the snapshot for that sha. A snapshot classified by older rules (`isClassifiedByCurrentRules` false; e.g. who a file is written for may have changed) is treated as a miss: the tree is fetched and classified again. Its commit histories are kept by the store, so they are not lost.
- A snapshot made from a truncated tree (`getFetchComplete()` false) is also treated as a miss, so snapshots saved before truncated trees were listed folder by folder get their missing files. The tree then comes from `tree.json` if it was saved, so a repository too big to list doesn't cost GitHub requests on every visit.
- `reply["sha"]` is the analyzed commit; the page sends it back to the other endpoints so they all describe the same commit.
