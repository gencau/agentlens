# permissions_handler (permissions_handler.h, permissions_handler.cpp)

The handler of `/api/permissions`. It reads the configuration files that may declare permissions, and leaves the reading of each format to `agentlens_core/analytics/permissions` (see its note).

## Design

- **Which files:** `mayDeclarePermissions` (core): settings, subagents, skills, commands, hooks and MCP files. Not context files or rules, which hold instructions, not permissions. Not plugin files or symlinks. Some files of these types give nothing (`copilot-setup-steps.yml`, Gemini commands), but listing exactly which ones would repeat the readers' choices in a second place.
- **Size cap before parsing:** `MAX_PERMISSIONS_FILE_SIZE = 256 KiB`, the same value as references. Every file is parsed (JSON, TOML, YAML or Starlark), and configuration files are small, so a larger file is listed with `too_large` and not fetched. The size comes from the tree, so the cap applies before the text is downloaded.
- **Snapshots saved without blob shas** get them from the tree, fetched at most once per request, as in topics and references.
- **The reply:**
  - `rules`, `modes`, `hooks`, `servers`: every file's records together, from `combinePermissions`. That applies what one file does to another: MCP servers turned off by a settings file, and `.geminiignore` turned off by `respectGeminiIgnore`. Each record keeps its `source`. Each rule also has `action` and `subjects`, its comparable form.
  - `agents`, `conflicts` (with `conflicts_cut`), `broad_grants`, `broad_restrictions`, `comparisons` and `file_differences`: how the rules compare (see "Comparing rules" in the core note). They refer to rules by their index in `rules`, to keep the reply small.
  - `files`: one entry per file. Each has `path`, `link`, `type`, `written_for` and `read`, plus:
    - `too_large`;
    - once read, `ok` (valid in its format) and `unread` (what the reader couldn't read).
  - `files_read` and `complete`.
- **Logged for debugging** (`logLine`), only when the result is computed, not when it comes from the cache:
  - a file over the size cap;
  - a file not valid in its format;
  - a file with unread entries, listed.

  To see the lines again, delete the commit's `permissions.json` or raise `PERMISSIONS_VERSION`.
- `permissions.json` is saved only when the snapshot is complete and every file under the cap was read.

### Version and limits

- `PERMISSIONS_VERSION` (permissions.json): raise it when a reader in `agentlens_core/analytics/permissions*.cpp`, `combinePermissions` or the reply changes.
  - 1: first version. It covers the five agents' settings, rules, policy, ignore, hook and MCP files and frontmatter.
  - 2: the notes on skills' and commands' `allowed-tools` and `disallowed-tools` no longer repeat what the rule says ("pre-approved while it runs"). The page labels these lines itself.
  - 3: rules compared: `action` and `subjects` on each rule, and `agents`, `conflicts`, `conflicts_cut`, `differences`, `file_differences`.
  - 4: `differences` became `comparisons`. These count the rules that cover a subject and have a `differs` flag, and they also keep subjects that every agent denies or asks about alike.
  - 5: only the agents the repository has files of their own for are compared (`configured`, collected from every config file's `written_for`, not only the files read for permissions).
  - 6: Findings uses `broad_grants` with narrower exceptions and `sole_for` on each conflict. Comparisons include unanimous grants and an `action` so distinct actions on the same subject can have different decisions.
  - 7: discard older results that could omit files found when a partial tree is completed at the same commit.
  - Version 8 adds `broad_restrictions` with the rule index and the agents for which a broad deny or approval requirement survives.
- `MAX_PERMISSIONS_FILE_SIZE = 256 KiB`: larger files are not read.

## Permission history

`GET /api/permission-history?repo=owner/repo&sha=<analyzed commit>&base=<earlier commit>` uses the commit histories loaded by Maintenance. Without `base` it selects the oldest available revision of a current permission file. Only a validated SHA from this snapshot's permission history can select a tree. A history with no earlier revision gives an empty `revisions` list.

The response includes the available `revisions`, the analyzed `head`, the chosen `base` and the `changes` from `analytics/permission_history`. The selected tree is classified in full so that files since deleted can participate. Both views share `readSnapshot`. Trees and blobs use their existing caches. The comparison itself is computed on demand, so the format of the existing `permissions.json` cache is unchanged.

The two file lists can finish at different times. If the analyzed commit is still partial, return `waiting_for_head` and let the main scan refresh Maintenance. Its file list determines which earlier revisions are eligible.

For an earlier commit selected by default, use `TreeMode::Preview` so a large tree can return the revision choices before listing its remaining directories. A progress reply carries `directories` and the selected SHA. The page pins that SHA as `base` on the next request. Explicit selections resume the earlier tree in batches with `TreeMode::Resume`. A failed request identifies the earlier commit and leaves the choices available. The main analysis stays on its own commit.

Only compare two complete trees. Oversized files, invalid files, unread entries and failed downloads can mimic removals. For these cases the response keeps the revision choices and gives the affected paths in `before_issues` and `after_issues` instead of a verdict.
