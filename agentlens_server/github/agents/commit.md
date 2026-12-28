# commit (commit.h, commit.cpp)

Types for the commit history of agent config files: one `GitHubCommit` (sha + committer date), the history of one file (`FileCommits`), and the histories of all config files of a snapshot (`CommitCollection`). It reads GitHub's REST and GraphQL replies and reads/writes the `commits.json` format the snapshot store keeps. The fetching itself happens in `request.cpp` (`getConfigHistories` and `fetchCommits`), and `updateCommits` (`handlers/commits_handler.cpp`) decides which files to fetch.

## Design

- `FetchStatus` records why a fetch ended, because the reason decides whether fetching again is worth it:
  - `Complete`: every page was fetched.
  - `Truncated`: the fetch stopped at `MAX_COMMIT_PAGES` (in `request.cpp`) on purpose. Fetching again for the same commit sha would stop at the same place, so retrying is pointless.
  - `Interrupted` means a page failed or the Code co-evolution batch ended with more folder pages available. Configuration files retry from the start. Folder histories resume from the saved page count.
- `CommitCollection::needsFetching` returns true only for files never fetched or `Interrupted`. Complete and truncated histories can't change for the same commit sha, so they are kept as they are.
- `CommitCollection` map semantics: a path missing from the map hasn't been fetched; a path with an empty list was fetched and had no commits. Keep these two cases distinct.
- `FileCommits::commits` is newest first, the order GitHub returns.
- `to_json(FileCommits)` writes both `"status"` and a boolean `"complete"`. `"complete"` exists for the web page, which only needs to know whether the history is whole; it is true only when status is `"complete"`.
- `FileCommits::from_json` backward compatibility: snapshots saved before `"status"` existed only have `"complete"`. For an incomplete one we can't tell whether it was truncated or interrupted, so it is read as `Interrupted`, which makes it get fetched again (the safe choice).
- `to_json(CommitCollection)` sets `j` to an empty object first, so an empty collection is written as `{}` rather than `null`.
- `isBotCommit` checks three signals, because GitHub marks bots in more than one way:
  - `"author": {"type": "Bot"}`;
  - an account login ending in `[bot]` (e.g. `dependabot[bot]`);
  - the git author name (`"commit": {"author": {"name": ...}}`) ending in `[bot]`. This one covers commits GitHub couldn't match to an account, where `"author"` is `null`.
  It is used by `parseGitHubCommits(..., skipBots=true)`, e.g. for `getFolderCommitsSince`, so Dependabot/Renovate/GitHub Actions commits don't count as human activity.
- `linearCommitRange` follows the parent SHA at every step, including bots. A merge, skipped parent or missing base leaves the range unverified. `changedFolders` includes the root, both names of a renamed file and each containing folder. Every commit matters because a later revert can hide an earlier change. At the 300-file boundary the list might be incomplete, so no folder is presumed unchanged.
- `FileCommits::fromGraphQL` accepts a history only when every node has a usable SHA and committer date and `hasNextPage` is explicitly false. A missing node or an ambiguous end of history could otherwise leave a gap permanently cached as complete. An empty array with a confirmed end is a valid history.
- `parseGitHubCommits` skips malformed entries instead of failing the whole page.
- `CommitCollection::setFileCommits` takes `FileCommits` by value and moves it into the map. A caller that passes `std::move(x)` gets a move all the way; a caller that passes a named value gets one copy (into the parameter). This is the usual C++ "take by value, then move" idiom.

## Gotchas

- `toString(FetchStatus)` and `fetchStatusFromString` must stay in sync: the strings are stored on disk in `commits.json`. Renaming one breaks reading old snapshots (`from_json` returns nullopt on an unknown status).
- `CommitCollection::from_json` fails the whole collection if any one file entry is malformed.
