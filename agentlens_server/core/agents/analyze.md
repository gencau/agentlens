# analyze (analyze.h, analyze.cpp)

`classifyTree` builds a `ConfigFileCollection` from a GitHub file listing. The Analyze handler calls it for the preview and the completed tree. Intermediate progress replies skip reclassifying the same partial listing and looking up symlinks again.

## Design

- Permission history uses `getAnalyzedRepo` to fetch and classify an earlier tree. It checks `AnalyzedRepo::m_complete` before comparing permissions. It uses the ordinary cache policy so viewing history cannot resume a saved partial scan.
- Files without a size in the tree are skipped (and logged) rather than failing the analysis.
- Symlinks: the tree only says an entry is a link; where it points is the content of its blob, so each target costs one extra GitHub request (`getSymlinkTarget`). `MAX_SYMLINK_TARGETS = 50` caps those requests so a repository full of links can't make one analysis send hundreds of requests. Targets beyond the cap stay unknown.
- A failed target lookup is logged and the target is left as `""` (unknown). It is not worth failing the whole analysis for.
