# request (request.h, request.cpp)

All calls to GitHub's REST and GraphQL APIs: repository metadata, branch head, tree, blobs, an owner's repos, commit histories, the files of a commit, comparisons between commits, and batched history queries. Most functions return a `GitHubResponse` (status, error message, parsed body) plus their result. Callers are mostly the request handlers in `handlers/`, `core/analyze.cpp` and `core/repo_tree.cpp`.

## Design

### Client setup and errors

- `githubClient` gives each thread one httplib client, set up once by `initGitHubClient` (`User-Agent: agentlens`, `Accept: application/vnd.github+json`, 5 s connect and 10 s read timeouts) with keep-alive on. Until December 2026 every call built a fresh client, so every request paid a new TCP and TLS handshake: about 0.4 s per request even for an empty answer, measured on PostHog's code evolution (82 folders, about 160 requests before the commit files). The client is per thread because an httplib client can't be used by two threads at once, and the server runs handlers on a thread pool. httplib checks a kept-alive socket before reusing it and retries once if GitHub closed it.
- It follows redirects because renamed repositories answer with a 301 to the new name.
- The token comes from the `GITHUB_TOKEN` environment variable (`pToken`) and is sent as a bearer token only when set and non-empty.
- `githubGet` and the GraphQL POST check the shared quota before sending and record the response headers afterward. When a background worker has no previous REST estimate, the first request runs alone to get the headers. The lock is released after that response. See [rate_limit.md](rate_limit.md).
- `BackgroundGitHubRequests` scopes the reserve and connection check to the calling thread, including each commit-file worker. It restores the previous setting when a handler returns early or a pool thread is reused. Keeping the check at the network boundary also covers paginated requests and fallback queries. Cache reads remain available. A request refused locally sets `blockedLocally` so it does not count as a GitHub request.
- `isStatusOk` maps a transport failure to 502, and reports a rate limit (403 or 429 with `x-ratelimit-remaining: 0`) with its own message so the user sees why. `isResponseValid` also requires a JSON body; invalid JSON becomes 502.
- `response.body` is set to `nullptr` before returning when callers only need the extracted result (owner repos, commit pages, commit files, comparisons, GraphQL). Commit and compare replies include patches, which can be big.

### Input validation

- `isValidOwnerName`: GitHub user/org names are letters, digits and hyphens, at most 39 characters (`MAX_OWNER_CHARS`). Checking this is also a security measure: the owner goes straight into the URL path, so the check keeps things like `../` out of it.
- `queryHistories` writes every value into the GraphQL query with `json(...).dump()`, which adds quotes and escapes. A path with quotes or braces can't break or inject into the query. Keep this when changing the query.

### Pagination and caps

- `getReposForOwner`: `REPOS_PER_PAGE = 100` is GitHub's maximum page size. `MAX_REPO_PAGES = 3` caps it at 300 repos; owners with more are cut off and reported with `m_complete = false`. Repos are sorted by most recently pushed, so the repos people most likely want end up in the pages we keep. A failure on a later page keeps the earlier pages (still marked incomplete); a failure on the first page is an error.
- Both REST paginators detect more pages from the `Link` header containing `rel="next"`.
- `fetchCommitPage` reads `COMMITS_PER_PAGE = 100` entries and appends the requested page. Empty paths select the entire repo. Empty dates select all history. Only the absence of a next link ends pagination, since bot filtering can leave even a full page empty.
- `fetchCommits` limits configuration file histories and individual path lookups to `MAX_COMMIT_PAGES = 5` (500 commits). Reaching the limit with more pages gives `FetchStatus::Truncated`. A failed page leaves an interrupted list.
- `getFolderCommitPage` leaves the page number to Code co-evolution. That handler saves progress across requests to cover a date range even in a folder with more than 500 commits.
- `getRecentCommitRange` asks for one page of up to `COMMITS_PER_PAGE` commits with their parents. Code evolution uses this only to check whether earlier folder histories apply. If the check fails it can always fetch fresh histories.
- `getCommitFiles`: Treat the first 300 files as the limit for one commit. Reject a malformed filename so that a missing path cannot make an affected folder look unchanged.
- `getChangedFiles` (compare API): GitHub lists at most 300 changed files in a comparison (`MAX_COMPARE_FILES`). A list of 300 or more is treated as cut short and returns nullopt. It asks with `per_page=1` because the comparison's commits are paged and we don't need them, while the files of the whole comparison come with the first page.

### What `getChangedFiles` is for

It only answers when `status == "ahead"`, i.e. head is base plus new commits. In that case a file not in the list has the same history at both commits, which lets `reuseEarlierHistories` in `handlers/commits_handler.cpp` copy commit histories from an earlier snapshot instead of fetching them again. If head isn't ahead (the branch was rewritten, or the commits diverge) the answer is nullopt. Renamed files are added under both their old and new names, since either path's history changed.

### GraphQL history queries (`getConfigHistories`, `getLastCommits`, `getCommitsTouching`)

- One GraphQL query asks about many paths at once, using aliases `p0`, `p1`, ... each doing `history(path: ..., <args>)` on the commit object. This is the same as `GET /commits?path=...` per path, but in one request.
- `PATHS_PER_QUERY = 15`: GitHub searches the whole history for each path (about 0.2 s per path on a big repository) and gives up on a query after 10 seconds. 15 paths stay well under that limit.
- `queryHistoriesInBatches`: when a batch fails (most likely too slow for GitHub), it is retried once as two halves before giving up. Answers from earlier batches are kept in `answers` even when a later batch fails, so callers get partial results.
- GraphQL answers HTTP 200 even when the query failed; the reason is in `"errors"`. `queryHistories` therefore checks `"errors"` and that the commit object exists.
- It reads nested keys with `json::value(key, default)`. On a `const json`, `operator[]` with a missing key is undefined behavior, while `value(...)` returns the default.
- `getConfigHistories` batches configuration files when a token is available and at least two paths are pending. A single path costs one REST request for the first page anyway. Most files fit in the first `COMMITS_PER_PATH` (100) commits. Only complete answers enter the collection, including those from successful batches before a failure. The caller uses the returned count for logging and checks the collection for paths still needing REST.
- `getLastCommits` result: a path no commit ever changed maps to `nullopt`; a path missing from the map wasn't answered (GitHub stopped answering). For a path that is gone at `sha`, the newest commit is the one that removed or renamed it.
- `getCommitsTouching`: `COMMITS_PER_PATH = 100` commits per path in one query. A path with more (`hasNextPage`), or with no answer, goes in the "not fully answered" list; its remaining commits are missing from the result set. A missing `pageInfo` is treated as "more pages" (the cautious reading).

### Small helpers

- `getBlobText` uses the `application/vnd.github.raw+json` media type for this request only, so GitHub returns the blob's bytes as they are instead of base64 inside JSON.
- `getSymlinkTarget` is `getBlobText`: a symlink's blob holds just the path it points to, e.g. `AGENTS.md` or `../AGENTS.md`.

### Tree requests (`fetchGitHubTree`)

- Request a single listing by commit SHA or directory tree SHA. A recursive response can be truncated. The caller in `core/repo_tree.cpp` handles splitting, caching, path prefixes and the request budget.
- Before directory caching, PostHog/posthog needed 47 extra requests, dotnet/runtime 20 and microsoft/typescript-go 14 in December 2026. The tree walk moved to `core` so the GitHub client can stay independent of the snapshot store.

## Gotchas

- Never log the token or the `Authorization` header; `pToken` is read once at startup from the environment.
- Don't build URLs or GraphQL queries from user input without validation (`isValidOwnerName`) or escaping (`json(...).dump()`).
- Raising `PATHS_PER_QUERY` makes GitHub time out on big repositories; the halving retry only helps once.
