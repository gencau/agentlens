# endpoints (endpoints.h)

The request handlers behind the server's `/api/*` routes. `main.cpp` checks the query parameters and calls one `handle*` function per route; each handler talks to GitHub (`github/`), runs the analytics (`analytics/`, `agentlens_core/`) and caches what it can through `JsonSnapshotStore` (`snapshot/store.h`). Every handler returns an `ApiResponse` holding a JSON body.

`endpoints.h` only includes the handler modules, so `main.cpp` needs one include:

- `repo_handlers`: `/api/health`, `/api/repos`, `/api/analyze`.
- `commits_handler`: `/api/getcommits`, plus the commit helpers the other handlers use (`updateCommits`, `changedBetween`, `hasInterrupted`, the commit-files cache).
- `code_evolution_handler`: `/api/codeevolution`.
- `references_handler`: `/api/references`, plus `hasReferences`, which topics uses too.
- `topics_handler`: `/api/topics`.
- `permissions_handler` serves `/api/permissions` and `/api/permission-history`.
- `handler_common`: what they all use (replies, snapshot loading, saved results, blob texts), the rules for `*_VERSION` constants, the pattern every analysis handler follows and the cache layout on disk.

## Design

- **One module per topic.** Until December 2026 every handler was in one `endpoints.cpp` (about 1,300 lines, with an anonymous namespace before each handler). It was split so each file has a single anonymous namespace for its private helpers and can be worked on alone. A helper used by more than one handler is declared in the header of the module that owns its topic (e.g. `getCommitFilesCached` in `commits_handler.h`), or in `handler_common.h` when it belongs to none.
- **Their own folder, `agentlens_server/handlers/`**, next to `analytics/`, `github/` and `snapshot/`, so the folders show the layers: `main` -> `handlers` -> `core` (analyze, repo_tree), `analytics`, `snapshot`, `github`. Nothing below includes a handler. They were in `core/` until December 2026. The folders don't enforce this: the server is one executable, not separate libraries.
- The modules are named `*_handler` so they don't clash with the analytics modules of the same topic (`analytics/code_evolution`, `analytics/references`, `analytics/topics`), which do the analysis on data the handlers fetch.
