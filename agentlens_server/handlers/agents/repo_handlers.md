# repo_handlers (repo_handlers.h, repo_handlers.cpp)

The handlers of `/api/health`, `/api/repos` (an owner's repositories, for the suggestions while typing) and `/api/analyze` (the config files of a repository's default branch, with their analytics).

## Design

- `saveConfigSnapshot` logs failures instead of returning them: by the time it runs, the GitHub requests have succeeded, so the user should still get the results even if the disk cache could not be written. It still carries a `TODO` about folders that already exist.

### /api/analyze (`handleAnalyze`)

- Looks up the branch head, then the snapshot for that sha. A snapshot classified by older rules (`isClassifiedByCurrentRules` false; e.g. who a file is written for may have changed) is treated as a miss: the tree is fetched and classified again. Its commit histories are kept by the store, so they are not lost.
- The browser requests `preview=1`. Return an existing snapshot, including a partial one, or classify the first recursive listing immediately. An API call without either parameter still tries a full batch before replying.
- When the preview is incomplete, the browser sends `sha` to continue. `loadSnapshot` validates the SHA and requires an existing snapshot. This pins each batch to the original commit without consulting a potentially moving branch head. The page keeps the branch name from the preview.
- A batch that made progress but exhausted its request budget replies with `complete: false` and a directory count. Failures return an error and leave the preview available. Only a completed walk replaces the partial configuration list. The page drives the requests so no server job has to outlive its client.
- `reply["sha"]` is the analyzed commit; the page sends it back to the other endpoints so they all describe the same commit.
