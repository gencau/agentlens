# request (request.h, request.cpp)

All calls to GitHub's REST and GraphQL APIs: repository metadata, branch head, tree, blobs, an owner's repos, commit histories, the files of a commit, comparisons between commits, and batched history queries. Each function returns a `GitHubResponse` (status, error message, parsed body) plus its result, and never throws. Callers are mostly the request handlers in `handlers/`, `core/analyze.cpp` and `core/repo_tree.cpp`.

## Design

### Client setup and errors

- `githubClient` gives each thread one httplib client, set up once by `initGitHubClient` (`User-Agent: agentlens`, `Accept: application/vnd.github+json`, 5 s connect and 10 s read timeouts) with keep-alive on. Until December 2026 every call built a fresh client, so every request paid a new TCP and TLS handshake: about 0.4 s per request even for an empty answer, measured on PostHog's code evolution (82 folders, about 160 requests before the commit files). The client is per thread because an httplib client can't be used by two threads at once, and the server runs handlers on a thread pool. httplib checks a kept-alive socket before reusing it and retries once if GitHub closed it.
- It follows redirects because renamed repositories answer with a 301 to the new name.
- The token comes from the `GITHUB_TOKEN` environment variable (`pToken`) and is sent as a bearer token only when set and non-empty.
- `isStatusOk` maps a transport failure to 502, and reports a rate limit (403 or 429 with `x-ratelimit-remaining: 0`) with its own message so the user sees why. `isResponseValid` also requires a JSON body; invalid JSON becomes 502.
- `response.body` is set to `nullptr` before returning when callers only need the extracted result (owner repos, commit pages, commit files, comparisons, GraphQL). Commit and compare replies include patches, which can be big.

### Input validation

- `isValidOwnerName`: GitHub user/org names are letters, digits and hyphens, at most 39 characters (`MAX_OWNER_CHARS`). Checking this is also a security measure: the owner goes straight into the URL path, so the check keeps things like `../` out of it.
- `queryHistories` writes every value into the GraphQL query with `json(...).dump()`, which adds quotes and escapes. A path with quotes or braces can't break or inject into the query. Keep this when changing the query.

### Pagination and caps

- `getReposForOwner`: `REPOS_PER_PAGE = 100` is GitHub's maximum page size. `MAX_REPO_PAGES = 3` caps it at 300 repos; owners with more are cut off and reported with `m_complete = false`. Repos are sorted by most recently pushed, so the repos people most likely want end up in the pages we keep. A failure on a later page keeps the earlier pages (still marked incomplete); a failure on the first page is an error.
- Both REST paginators detect more pages from the `Link` header containing `rel="next"`.
- `fetchCommits` (behind `getGitHubCommits` and `getFolderCommitsSince`): `COMMITS_PER_PAGE = 100`, at most `MAX_COMMIT_PAGES = 5` (500 commits). Stopping at the cap is deliberate and gives `FetchStatus::Truncated`; a failed page gives `Interrupted` with the commits collected so far, since fetching again may get the rest (see `agents/commit.md`). An empty `path` or `since` is left out of the request: no path means the whole repo, no since means all history.
- `getCommitFiles`: GitHub lists at most 300 files for one commit.
- `getChangedFiles` (compare API): GitHub lists at most 300 changed files in a comparison (`MAX_COMPARE_FILES`). A list of 300 or more is treated as cut short and returns nullopt. It asks with `per_page=1` because the comparison's commits are paged and we don't need them, while the files of the whole comparison come with the first page.

### What `getChangedFiles` is for

It only answers when `status == "ahead"`, i.e. head is base plus new commits. In that case a file not in the list has the same history at both commits, which lets `reuseEarlierHistories` in `handlers/commits_handler.cpp` copy commit histories from an earlier snapshot instead of fetching them again. If head isn't ahead (the branch was rewritten, or the commits diverge) the answer is nullopt. Renamed files are added under both their old and new names, since either path's history changed.

### GraphQL history queries (`getLastCommits`, `getCommitsTouching`)

- One GraphQL query asks about many paths at once, using aliases `p0`, `p1`, ... each doing `history(path: ..., <args>)` on the commit object. This is the same as `GET /commits?path=...` per path, but in one request.
- `PATHS_PER_QUERY = 15`: GitHub searches the whole history for each path (about 0.2 s per path on a big repository) and gives up on a query after 10 seconds. 15 paths stay well under that limit.
- `queryHistoriesInBatches`: when a batch fails (most likely too slow for GitHub), it is retried once as two halves before giving up. Answers from earlier batches are kept in `answers` even when a later batch fails, so callers get partial results.
- GraphQL answers HTTP 200 even when the query failed; the reason is in `"errors"`. `queryHistories` therefore checks `"errors"` and that the commit object exists.
- It reads nested keys with `json::value(key, default)`. On a `const json`, `operator[]` with a missing key is undefined behavior, while `value(...)` returns the default.
- `getLastCommits` result: a path no commit ever changed maps to `nullopt`; a path missing from the map wasn't answered (GitHub stopped answering). For a path that is gone at `sha`, the newest commit is the one that removed or renamed it.
- `getCommitsTouching`: `COMMITS_PER_PATH = 100` commits per path in one query. A path with more (`hasNextPage`), or with no answer, goes in the "not fully answered" list; its remaining commits are missing from the result set. A missing `pageInfo` is treated as "more pages" (the cautious reading).

### Small helpers

- `getBlobText` uses the `application/vnd.github.raw+json` media type for this request only, so GitHub returns the blob's bytes as they are instead of base64 inside JSON.
- `getSymlinkTarget` is `getBlobText`: a symlink's blob holds just the path it points to, e.g. `AGENTS.md` or `../AGENTS.md`.
### Truncated trees (`getGitHubTree`)

- GitHub cuts a recursive tree listing at a fixed size (about 7 MB, or 100,000 entries) and sets `"truncated": true`. Asking again gives the same cut, so a second try doesn't help.
- When that happens, `listTreeInParts` lists the tree folder by folder, as GitHub's docs suggest: the root without recursion, then each folder recursively, splitting again any folder that is itself truncated. Paths of the parts are prefixed with their folder so the result looks like one recursive listing.
- Measured in December 2026: PostHog/posthog needed 47 extra requests (59,851 entries in the truncated listing, 89,254 in full), dotnet/runtime 20, microsoft/typescript-go 14. One level of splitting was enough except in dotnet/runtime (two). The first fetch takes 10 to 25 s on those repos.
- `MAX_TREE_REQUESTS = 100` caps the extra requests so one huge repository can't use up the hourly limit (5,000 requests). If the cap is reached or any part fails, the truncated listing is returned with `complete = false`, as before this fallback existed.
- `fetchTree` with a commit sha works for the root: GitHub accepts a commit sha where a tree sha is expected.
- Callers should go through `getRepoTree` (`core/repo_tree.cpp`), which saves the tree per commit, rather than calling `getGitHubTree` directly.

## Gotchas

- Never log the token or the `Authorization` header; `pToken` is read once at startup from the environment.
- Don't build URLs or GraphQL queries from user input without validation (`isValidOwnerName`) or escaping (`json(...).dump()`).
- Raising `PATHS_PER_QUERY` makes GitHub time out on big repositories; the halving retry only helps once.
