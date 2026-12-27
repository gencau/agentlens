# repo_tree (repo_tree.h, repo_tree.cpp)

`getRepoTree` returns a commit's file listing and whether it is complete. Analysis, code evolution, references, topics and permissions share it. The tree walk lives in `core` because it uses both the GitHub client and the snapshot store.

## Two levels of caching

- `<commitSha>/tree.json` keeps the flat file list used by `parseFilesFromJson`. Only the path, type, size, mode and blob SHA are needed. The shape is unchanged, so existing complete listings still work. Raise `TREE_VERSION` if the stored fields change.
- Most commits need just one recursive request. When GitHub truncates it, fetch the root without recursion and visit each child directory by its Git tree SHA. Only this fallback uses the directory cache. This keeps the ordinary case cheap.
- `trees/<treeSha>.json` is shared by commits of the same repository. A tree SHA identifies the contents independently of where the directory appears. Paths inside each listing stay relative. The walk adds the current prefix when assembling the commit, including when the same directory appears twice or has moved.
- A complete recursive listing contains just the files below that directory. If GitHub truncates it, save the complete shallow listing instead. The shallow listing also contains child tree SHAs, so the next walk can reach those children without retrying the oversized request. Keep the files of a directory ahead of child directories to preserve the order used for symlink lookups.
- Each complete listing is saved immediately through the store's atomic writes. An interrupted walk can therefore reuse the parts that succeeded. Never cache a truncated response as a directory. Bad cache entries are fetched again. Check child SHAs before using them as filenames and reject cycles on the current path. Raise `DIRECTORY_VERSION` for changes to the directory format.

## Partial results

- `MAX_TREE_REQUESTS` limits each batch to 100 additional GitHub requests. Cache hits are free. The log reports both counts. A batch can continue automatically only if it exhausted this budget and saved new directories without a cache error. A failed or malformed GitHub response stops the walk. Check for a disconnected client before each new directory request.
- If a part fails or the budget runs out, keep the original truncated list with `complete: false`. A partly assembled walk may cover less of the repository. Only replace that list when all children have been visited.
- `TreeMode::Preview` returns the initial recursive listing without waiting for the fallback. `TreeMode::Resume` starts a batch from the shallow root and reuses the saved directory listings. `TreeMode::Normal` preserves the existing behavior for other tabs, which reuse any saved commit tree. The progress count is the number of directory listings visited in the current traversal including hits. Adding counts across batches would count earlier directories twice.
- When the same commit becomes complete, newly found configuration files must take part in the analyses. Permissions, topics, references and code evolution only save final results for complete snapshots.
