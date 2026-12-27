# analyze (analyze.h, analyze.cpp)

`classifyTree` builds a `ConfigFileCollection` from a GitHub file listing. The Analyze handler calls it for the preview and the completed tree. Intermediate progress replies skip reclassifying the same partial listing and looking up symlinks again.

## Design

- Permission history now calls `classifyTree` only after finishing the earlier tree. Its old `getAnalyzedRepo` wrapper reused a truncated listing and classified it on every retry. The handler now controls when to resume and can release the file listing before reading permission files.
- Files without a size in the tree are skipped (and logged) rather than failing the analysis.
- Symlinks: the tree only says an entry is a link; where it points is the content of its blob, so each target costs one extra GitHub request (`getSymlinkTarget`). `MAX_SYMLINK_TARGETS = 50` caps those requests so a repository full of links can't make one analysis send hundreds of requests. Targets beyond the cap stay unknown.
- A failed target lookup is logged and the target is left as `""` (unknown). It is not worth failing the whole analysis for.
