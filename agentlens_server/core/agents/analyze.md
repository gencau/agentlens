# analyze (analyze.h, analyze.cpp)

Builds the list of agent configuration files for one commit of a repository: it gets the Git tree (`getRepoTree`, see `repo_tree.md`), classifies the paths with `classifyConfigs` (agentlens_core), and returns them as a `ConfigFileCollection`. `handleAnalyze` in `repo_handlers.cpp` calls `getAnalyzedRepo` on a snapshot cache miss and saves the result as a snapshot.

## Design

- `AnalyzedRepo::m_complete` is false when the tree couldn't be listed completely; `handleAnalyze` stores it in the snapshot and returns it as the reply's `complete`.
- Files without a size in the tree are skipped (and logged) rather than failing the analysis.
- Symlinks: the tree only says an entry is a link; where it points is the content of its blob, so each target costs one extra GitHub request (`getSymlinkTarget`). `MAX_SYMLINK_TARGETS = 50` caps those requests so a repository full of links can't make one analysis send hundreds of requests. Targets beyond the cap stay unknown.
- A failed target lookup is logged and the target is left as `""` (unknown). It is not worth failing the whole analysis for.
