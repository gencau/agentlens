# Limitations

What AgentLens can and cannot tell you, and where its numbers may be incomplete. Each analysis marks a result it could not finish with `"complete": false`, and the page shows a note; this file explains the limits behind those notes, and the ones that no flag reports.

The values in the last section are the current constants in the code. Change them here when they change there.

## What is analyzed

- **GitHub only.** Repositories are read through GitHub's REST and GraphQL APIs. GitLab, Bitbucket and GitHub Enterprise servers are not supported. The core library can also scan a local folder, but the server and its analyses work only on GitHub.
- **One commit: the head of the default branch** at the time of the analysis. Other branches, pull requests and tags are not analyzed. Every tab describes that same commit, even if the branch moves on while the page is open.
- **Five agents:** Claude Code, Codex, Gemini CLI, GitHub Copilot and Cursor, plus the formats they share (`AGENTS.md`, `.agents/skills`, `.mcp.json`, Agent Plugins). Configuration for other agents is not recognised. The rules follow each agent's documentation as of December 2026; files that appear after that date, or under new names, are missed until the rules are updated.
- **A token is needed in practice.** With a `GITHUB_TOKEN`, GitHub allows 5,000 REST requests an hour; without one, 60, and its GraphQL API, which code evolution and references use to search histories, refuses to answer at all. A large repository can use hundreds of requests on its first analysis. When GitHub refuses, AgentLens shows what it has, marks it incomplete, and continues on a later request.

## Finding configuration files

- **Paths only.** Files are classified from their path and name, never their content. As a result:
  - hooks and MCP servers configured inside a settings file count as `Settings`, not as hooks or MCP servers;
  - `AGENTS.md` is not listed as read by Claude, because Claude Code reads it only when there is no `CLAUDE.md`, which a path rule can't express;
  - a bare `plugin.json` counts as a plugin only when its folder also holds plugin files, since other tools use the same file name.
- **Not recognized:** `.vscode/settings.json`, though it can hold Copilot's tool approvals, because most repositories have it for editor settings only; and the `.grok/` files of "Grok Build", the name Cursor's docs now use, until it is clear whether that is a separate agent.
- **Very large trees.** GitHub cuts a file listing at about 100,000 entries or 7 MB. The page shows partial results and scans the remaining directories in the background while the page is open. Each batch makes up to 100 extra requests. A scan can use several batches and consume a substantial share of the GitHub quota. The count updates between batches. Completed directory listings are reused across commits when their Git tree SHA matches.
- **Stopping and resuming.** Stop keeps the partial results visible. A request already sent to GitHub can still finish. The scan also stops on errors or lack of progress. Resume or Try again continues at the same commit. Opening a different repository cancels the previous scan. The page refreshes the file list and open tabs when the full tree is ready.
- **Symlink targets.** For at most 50 symlinked configuration files per analysis, AgentLens looks up where the link points. Beyond that, a link is still shown as a link, but its target is unknown.

## Commit histories

- **Batching requires a GitHub token.** When multiple configuration files need histories, AgentLens can query up to 15 paths at once with GraphQL. It uses REST for histories longer than 100 commits, missing or unusable answers, a single pending file, or runs without a token.
- **At most 500 commits per file** (5 pages of 100). Older commits of a busy file are not fetched; the file is marked as cut off. Fetching again for the same commit gives the same cut.
- **No rename tracking.** A file's history starts at its current path. Commits made under an earlier name are not included, and deleted files are not seen at all.
- **Committer dates.** Dates are when a commit was committed, not authored. A rebased commit carries the date of the rebase.
- **Bots.** Commits by bots (Dependabot, Renovate, GitHub Actions and others) are left out when counting code changes. They are kept in configuration files' own histories.
- **Co-evolution pairs.** Pairs need at least two shared commits. The pair analysis excludes commits touching more than ten configuration files from shared, total and subsequent counts. The chart still includes them. Only configuration paths in the available histories count toward that cutoff. Missing history can hide joint edits or make a bulk change look smaller. Subsequent edits have a strictly later committer date than the latest observed joint edit.

## Code evolution

How much code changed in the folder a configuration file applies to after its last edit, within the 365 days ending at the analyzed commit.

- **Only context files and rules.** Commands, subagents, skills, hooks, settings, MCP and plugin files are not compared, because they are used on demand or configure the agent; they are listed as not compared.
- **Scope is a folder.** A file applies to its folder and everything below it, cut at the first hidden folder: `packages/web/.claude/rules/x.md` applies to `packages/web`. Instructions that talk about other parts of the repository are not matched to those parts.
- **Rules with globs** (`globs`, `paths`, `applyTo` in the frontmatter) count only the source files their globs match, read from the folder the rule applies to. A rule without globs, or a Cursor rule with `alwaysApply: true`, counts its whole folder, including Copilot instructions without `applyTo`, which Copilot only uses when attached by hand. Globs matching more than 300 source files have every commit's files fetched instead of one query, so a reload may be needed. Without the full tree, every commit's files are fetched too. When GitHub's query is used, files deleted since aren't seen.
- **What counts as code** is decided from the path: everything that is not a configuration file, a doc (by extension, name or a `docs/` folder) or a lockfile. Generated files, test fixtures, images and data files therefore count as code.
- **Folders with only docs and configuration** are left out. Deciding this needs the full file tree; if it was cut, every file is kept.
- **Counts are commits, not size.** A one-line fix and a rewrite each count as one commit.
- **Shared scopes.** The largest observed count for any one file determines the scope's rank. A difference from the newest file's count does not establish that the older file needs updating.
- **Same-second commits.** A commit made in the same second as the configuration change is treated as part of it and not counted.
- **Reuse across commits.** Code co-evolution checks for unchanged folders when at least three non-root folders have cached histories. It checks up to one page of 100 recent commits, stopping at two fewer commits than candidate folders to keep the check economical. A merge, a larger gap or a possibly incomplete list of changed files means fresh folder histories are needed. The root history is always refreshed for a new snapshot.
- **Per request:** at most 200 commits have their file lists fetched. This includes any file lists fetched to check earlier folder histories. The page shows partial results and automatically requests another batch while it makes progress. Stop keeps saved work. Closing Maintenance or leaving the page stops the scan. Commits whose file lists are not needed (most of them) are counted without fetching. Then the number of distinct source files is unknown and shown as such.
- **GitHub quota.** Code co-evolution pauses at 500 remaining REST requests to leave room for other analyses. The estimate uses GitHub response headers and cannot account for other clients in real time. With an hourly allowance of 500 or less, including anonymous access, only cached work is reliably available for this analysis. After a rate limit, Resume becomes available at the reported reset or retry time. A secondary limit with no wait time pauses requests for at least one minute.
- **Parallel requests.** Commit file lists are fetched 3 at a time, although GitHub advises sending requests one at a time. If GitHub's secondary rate limit is hit, the request stops and keeps what it has, and the other tabs may also be refused for a minute or more.
- **Counting period.** Code co-evolution alone looks back up to 365 days from the analyzed commit's committer date. Each file counts changes strictly after its last edit or the start of that period, whichever is later. Older files keep their actual edit dates. A full count for the period can omit earlier changes since the edit.
- **Busy folders.** Each batch reads up to five pages of 100 commits per folder. The scan follows the remaining pages until it covers the period or pauses. A plus sign marks an unfinished count. A busy folder can require many requests even within a year.
- **Large commits.** GitHub lists at most 300 files for one commit, so source files beyond that are not seen.

## Broken references

Paths, `@` imports, links and globs a configuration file mentions, checked against the repository.

- **Found by heuristics, not parsed.** References are recognised from how a word looks. Some are missed and some non-files are picked up:
  - a word in prose counts only with a folder and an extension (`src/main.ts`); a bare name like `package.json` counts only in backticks or a link, and only with a common file extension;
  - in plain prose, dotfile names longer than 12 letters (`.gitattributes`) are not recognised;
  - paths inside fenced code blocks are skipped, since they are usually examples;
  - placeholders (`path/to/...`, `<name>`, `foo`) and technology names (`Node.js`) are ignored.
- **Unknown rather than missing.** A reference is reported as Unknown, not broken, when it can't be decided: build output and ignored folders (`node_modules`, `dist`, `.env`), a bare name found nowhere (often a file the build creates), a path that was never in the repository's history, or any reference when the file tree was cut.
- **Which files are read:** Markdown configuration files (`.md`, `.mdc`, `.cursorrules`) up to 256 KiB. Symlinks are read through the file they point to.
- **Per request:** at most 400 paths are looked up in the history and 100 commits fetched to tell a rename from a deletion. The rest continues on a reload.
- **"Moved"** is only suggested when the file name is used one to three times in the repository; for common names (`index.ts`, `README.md`) it can't tell where a file went.
- **Grouping by commit.** Two or more current references can point to paths deleted or renamed in the same commit. That commit may predate the references. Only references with a known change commit are grouped.

## Topics

What context files talk about, in the 16 categories of Chatlatanagulchai et al.

- **Headings only.** Topics come from a file's headings (H1 to H3), not the text under them. A section may cover more than its title says.
- **English word lists.** Headings are matched against English word lists. Non-English headings, and accented letters, are not matched.
- **Agreement with hand labels:** micro F1 0.79 against the paper's labels, the same as the paper's GPT-5 baseline. Per-category scores and known weak spots are in [methods/topics-classifier-evaluation.md](methods/topics-classifier-evaluation.md).
- Only context files are read (`CLAUDE.md`, `AGENTS.md`, `copilot-instructions.md`, ...), not rules, skills or commands.

## Context file mirroring

Context files in one folder that give different agents the same instructions, and whether they stay in step.

- **Same folder only.** Files in different folders are never compared.
- **History, not content.** "Behind" counts commits that changed another copy after this one last changed. It does not compare the texts: two copies can differ while counted as updated together, or be equivalent while counted as behind. Only identical files (same git blob) are known to match.
- **Pointers.** A file of at most 150 bytes is treated as a pointer to another file ("See AGENTS.md"), not a copy, and never drifts.
- The 500-commit cap per file applies; a cut-off history may undercount.

## When each type appeared

- The first commit of a configuration type is the oldest commit of its current files at their current paths. Because renames are not followed, deleted files are not seen and histories are capped, a type may be older than reported.

## Reading configuration data

Not shown on the page yet: the frontmatter and JSON, TOML and YAML content of configuration files, read for analyses to come.

- **Format from the extension.** `.md`/`.mdc` give their frontmatter, `.json`, `.toml`, `.yml`/`.yaml` their content. Codex `.rules` files (Starlark) and the ignore files are read only by the permissions readers.
- **Frontmatter that isn't valid YAML** (Cursor's unquoted `globs: *.ts`) is read line by line: top-level `key: value` lines and `- item` lists only, without nested fields.
- **YAML values are typed as YAML reads them**: an unquoted `1.10` is the number 1.1. Infinity, NaN and integers beyond 64 bits stay text.
- **YAML values longer than 64 characters are always text**, never numbers.
- **Large YAML documents are rejected**: more than 100,000 values once aliases are expanded, or nesting deeper than 64 levels.
- JSON may have comments and trailing commas. Only the first document of a multi-document YAML file is read.

## Permissions

What configuration files allow, ask about or deny, compared across agents (Analytics, Permissions tab).

- **Read**: the settings, rules, policy, ignore, hook and MCP files of Claude Code, Codex, Gemini CLI, Cursor and Copilot, and the frontmatter of their subagents, skills and commands.
- **Codex `.rules` files are not run**: only top-level calls with literal arguments are read. Variables, loops, functions and `load` are listed as unread, with their line.
- **Gemini policies are shown as having no effect**: Gemini doesn't load a project's policies yet. Their priorities are kept in a note, not used to settle conflicts.
- **Plugin files are not read**: they apply only once the plugin is installed.
- **Patterns are kept as written**, in their agent's syntax, not translated into a common one. A Claude pattern that Copilot also applies (from `.claude/skills` or `.claude/commands`) is assumed to mean the same to Copilot.
- **Hooks**: only their event, matcher, condition and command are known; what they block is decided by their script.
- **What the user's own settings or trust choice do is unknown**: a rule marked as applying after trust may never apply.
- **Undefined values are not interpreted**: Codex's MCP approval modes are shown as written.
- **Files over 256 KiB are not read**; they are listed as too large.
- **Conflicts and the comparison between agents are found by matching patterns in one form**, which is approximate:
  - commands are compared by word prefix;
  - paths and hosts only when written the same way, apart from `./`, `**/` and a folder's `/**`;
  - other globs are compared as text, so `.env` and `.env*` count as different.
  - Only agents with a file in their own format are compared. Agents that only read another agent's files or shared files (AGENTS.md, `.agents/skills`, `.mcp.json`) are left out, and so are rules only they apply.
- **Findings** use the same approximate matches. Broad grants (allow) and broad restrictions (ask or deny) cover an entire target, all tools on one MCP server or a command with any arguments. Both categories exclude implicit rules and tool availability lists. A sole restriction is the only matching rule that covers the whole grant. Narrower restrictions may still apply. Trust counts describe declarations, including restrictions, and can include overridden entries if the conflict list was cut short.
- **Effects between files** include MCP servers turned off by a settings file, `.geminiignore` turned off by `respectGeminiIgnore` and hooks marked off by an applicable `disableAllHooks` setting. The analysis leaves Gemini's `mcp.allowed` allowlist and individual server approvals unresolved.

## Permission history

- The Maintenance tab compares two repository trees. The earliest selectable commit is the oldest available change to a current permission file at its current path. The history limits above apply. Files deleted since the chosen commit are included when present in its tree. Changes reversed between the two commits are invisible.
- A complete scan of the analyzed commit does not guarantee a complete earlier file list. Permission history automatically resumes the earlier scan in batches under the same request limit. Changing commits or stopping the scan keeps completed directory listings for later.
- The comparison uses today's readers for both commits and ranks declared decisions and tool availability. It excludes modes, hook behavior, server definitions and rules without a comparable subject. Incomplete trees and reported file or parsing problems prevent a verdict.
- Only comparable decisions at both commits contribute to the direction of change. If a matching rule exists at only one commit, the page shows the change in coverage and leaves the effect of defaults and user settings open. Switching between availability and approval has no direction.
- Requiring trust for an existing allowance narrows the grant. Requiring trust for an existing denial weakens the restriction. A change to trust alone for a prompt has no direction. The comparison includes a project-wide rule that still covers a command after its skill loses its last rule. It cannot tell from the rules alone whether the skill still exists or whether the user trusts the folder.
- The counts are per agent, scope, action and subject. One rule can affect many subjects. Changes in both directions yield a mixed result regardless of the counts.

## Caching and the server

- **Results are cached per commit, forever.** A commit never changes, so a finished result is reused. Partial results are not saved, so a reload continues. A result computed by older rules is recomputed once its version number is raised.
- **Cache in `/tmp/agentlens`.** It is cleared on reboot, has no size limit and is never pruned. A large repository can take 10 MB or more per commit for file listings. Repositories that require separate directory requests also store those listings once per distinct tree SHA.
- **One user, local only.** The server listens on `localhost:8080` and is not built for concurrent users: two requests for the same commit at the same time may both fetch from GitHub.
- **Owner listing:** the 300 most recently pushed repositories of an owner are listed.

## Values

| Limit | Value | Where |
|---|---|---|
| Extra requests per batch to list a cut tree | 100 | `MAX_TREE_REQUESTS`, `core/repo_tree.cpp` |
| Symlink targets per analysis | 50 | `MAX_SYMLINK_TARGETS`, `core/analyze.cpp` |
| Commits per configuration file or individual path lookup | 500 (5 × 100) | `MAX_COMMIT_PAGES`, `github/request.cpp` |
| Code co-evolution lookback | 365 days | `CODE_HISTORY_DAYS`, `analytics/code_evolution.cpp` |
| Folder history pages per folder per code co-evolution batch | 5 × 100 commits | `FOLDER_PAGES_PER_BATCH`, `handlers/code_evolution_handler.cpp` |
| Minimum shared commits for a pair | 2 | `MIN_SHARED_EDITS`, `web/js/maintenance/joint-edits-data.js` |
| Configuration paths per commit in pair counts | 10 | `MAX_FILES_PER_EDIT`, `web/js/maintenance/joint-edits-data.js` |
| Pairs shown at a time | 5 | `PAGE_SIZE`, `web/js/maintenance/joint-edits.js` |
| Repositories per owner | 300 (3 × 100) | `MAX_REPO_PAGES`, `github/request.cpp` |
| Changed files in a comparison | 300 (GitHub's limit) | `MAX_COMPARE_FILES`, `github/request.cpp` |
| Paths per GraphQL history query | 15 | `PATHS_PER_QUERY`, `github/request.cpp` |
| REST requests reserved for other analyses | 500 | `REST_RESERVE`, `github/rate_limit.h` |
| Commit file lists per code evolution request | 200 | `MAX_COMMIT_DETAILS`, `handlers/code_evolution_handler.cpp` |
| Non-source files per folder for the GraphQL shortcut | 300 | `MAX_NON_SOURCE_PATHS`, `handlers/code_evolution_handler.cpp` |
| Source files a rule's globs match for the GraphQL query | 300 | `MAX_GLOB_PATHS`, `handlers/code_evolution_handler.cpp` |
| Commit file lists fetched at once | 3 | `GITHUB_WORKERS`, `handlers/code_evolution_handler.cpp` |
| History paths per references request | 400 | `MAX_HISTORY_PATHS`, `handlers/references_handler.cpp` |
| Rename checks per references request | 100 | `MAX_RENAME_REQUESTS`, `handlers/references_handler.cpp` |
| Largest file read for references | 256 KiB | `MAX_REFERENCE_FILE_SIZE`, `handlers/references_handler.cpp` |
| Largest file read for permissions | 256 KiB | `MAX_PERMISSIONS_FILE_SIZE`, `handlers/permissions_handler.cpp` |
| Permission conflicts listed | 500 | `MAX_CONFLICTS`, `agentlens_core/analytics/permissions.h` |
| Commands of one Codex rule compared (alternatives) | 32 | `MAX_SUBJECT_VALUES`, `agentlens_core/analytics/permissions.h` |
| Values in one YAML document | 100,000 | `MAX_VALUES`, `agentlens_core/parsers/yaml_parser.cpp` |
| Nesting in one YAML document | 64 | `MAX_DEPTH`, `agentlens_core/parsers/yaml_parser.cpp` |
| Longest YAML value read as a number | 64 characters | `MAX_NUMBER_LENGTH`, `agentlens_core/parsers/yaml_parser.cpp` |
| Nesting in a Starlark call's arguments | 64 | `MAX_DEPTH`, `agentlens_core/parsers/starlark_parser.cpp` |
| Unclassified headings listed | 40 | `MAX_UNCLASSIFIED`, `handlers/topics_handler.cpp` |
| Deepest heading for topics | H3 | `MAX_TOPIC_LEVEL`, `analytics/topics.h` |
| Largest file treated as a pointer | 150 bytes | `POINTER_MAX_SIZE`, `analytics/drift.h` |
| Longest extension in prose | 12 characters | `hasFileExtension`, `analytics/references.cpp` |
