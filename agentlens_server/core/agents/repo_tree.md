# repo_tree (repo_tree.h, repo_tree.cpp)

Gives a commit's file tree, saved per commit as `<sha>/tree.json`: `getRepoTree`. Used by `analyze` and by the code evolution, references and topics handlers.

## Design

- **Its own module, not in `analyze`.** It was in `analyze.cpp` until December 2026 because analysis was its first caller, so the code evolution, references and topics handlers had to include `analyze.h` just for the tree. Now only `repo_handlers` (the `/api/analyze` route) includes `analyze.h`. It isn't in `handlers/handler_common` because `analyze` uses it too, and `core/` must not depend on `handlers/`: handlers sit on top (`main` -> `handlers` -> `core`, `analytics`, `snapshot`, `github`).
- **The one way to get a commit's tree.** It reads `<sha>/tree.json` when it was saved with the current `TREE_VERSION`, and otherwise fetches it (`getGitHubTree`, which lists a truncated tree folder by folder) and saves it. Before this cache, analyze, code co-evolution, references and topics each fetched the tree again; for a big repository that is now 15 to 50 requests and tens of seconds, so it is paid once per commit.
- Only file entries are saved, with the fields `parseFilesFromJson` reads (path, type, size, mode, sha). GitHub's `url` fields and folder entries are dropped. Even so, a tree.json is about 10 MB for a repository of 60,000 to 80,000 files.
- An incomplete tree (more than `MAX_TREE_REQUESTS`, or a failed part) is saved too, with `"complete": false`. Not saving it would make every request repeat up to 100 requests for the same result. The cost is that a part that failed by bad luck stays missing for that commit; the next commit fetches again.
- Raise `TREE_VERSION` if what is saved changes, e.g. a new field that callers need.
