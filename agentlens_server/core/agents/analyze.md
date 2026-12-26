# analyze (analyze.h, analyze.cpp)

Builds the list of agent configuration files for one commit of a repository: it fetches the Git tree from GitHub, classifies the paths with `classifyConfigs` (agentlens_core), and returns them as a `ConfigFileCollection`. `handleAnalyze` in `repo_handlers.cpp` calls `getAnalyzedRepo` on a snapshot cache miss and saves the result as a snapshot.

## Design

- `getRepoTree` is the one way endpoints get a commit's tree. It reads `<sha>/tree.json` when it was saved with the current `TREE_VERSION`, and otherwise fetches it (`getGitHubTree`, which lists a truncated tree folder by folder) and saves it. Before this cache, analyze, code co-evolution, references and topics each fetched the tree again; for a big repository that is now 15 to 50 requests and tens of seconds, so it is paid once per commit.
- Only file entries are saved, with the fields `parseFilesFromJson` reads (path, type, size, mode, sha). GitHub's `url` fields and folder entries are dropped. Even so, a tree.json is about 10 MB for a repository of 60,000 to 80,000 files.
- An incomplete tree (more than `MAX_TREE_REQUESTS`, or a failed part) is saved too, with `"complete": false`. Not saving it would make every request repeat up to 100 requests for the same result. The cost is that a part that failed by bad luck stays missing for that commit; the next commit fetches again.
- Raise `TREE_VERSION` if what is saved changes, e.g. a new field that callers need.
- `AnalyzedRepo::m_complete` is false when the tree couldn't be listed completely; `handleAnalyze` stores it in the snapshot and returns it as the reply's `complete`.
- Files without a size in the tree are skipped (and logged) rather than failing the analysis.
- Symlinks: the tree only says an entry is a link; where it points is the content of its blob, so each target costs one extra GitHub request (`getSymlinkTarget`). `MAX_SYMLINK_TARGETS = 50` caps those requests so a repository full of links can't make one analysis send hundreds of requests. Targets beyond the cap stay unknown.
- A failed target lookup is logged and the target is left as `""` (unknown). It is not worth failing the whole analysis for.
