# permissions (permissions.h, permissions.cpp, permission_readers.h, permissions_*.cpp)

`readPermissions` turns one configuration file into records:
- `PermissionRule`s: allow, ask or deny something.
- `AgentMode`s: settings of the whole agent or of a subagent.
- `HookCheck`s: hooks that may block actions.
- `McpServer`s: servers that add tools.

The formats come from `methods/agent-permission-formats.md`. This note covers all the files of the module.

## Files

- `permissions.h`: the records, `readPermissions`, `toolList`, `toolTarget`. The only header other code includes.
- `permission_readers.h`: what the readers share. It declares one reader per agent and the helpers (`valueAt`, `addRules`, `addMode`, `addHooks`, `addMcpServers`, `addIgnoreLines`, `addSubagentTools`).
- `permissions.cpp`: the enums' names, the helpers, the dispatch on `writtenFor`, and the JSON output.
- One file per agent:
  - `permissions_claude.cpp`: `.claude/settings*.json`, and the frontmatter of agents, skills and commands.
  - `permissions_codex.cpp`: `.codex/config.toml`, `.codex/hooks.json`, `.codex/agents/*.toml`, `.codex/rules/*.rules`.
  - `permissions_gemini.cpp`: `.gemini/settings.json`, `.gemini/policies/*.toml`, `.gemini/agents`, `.geminiignore`.
  - `permissions_cursor.cpp`: `.cursor/permissions.json`, `sandbox.json`, `cli.json`, `hooks.json`, `mcp.json`, `.cursor/agents`, `.cursorignore`.
  - `permissions_copilot.cpp`: `.github/copilot/settings*.json`, `.github/hooks`, `.github/agents` and `chatmodes`, `.github/prompts`, `.github/skills`, `.github/mcp.json`, `.vscode/mcp.json`.
  - `permissions_shared.cpp`: formats no single agent owns (`writtenFor` 0): `.mcp.json` and `.agents/skills`.
- `permissions_compare.cpp`: each rule's subject in one form, and the comparisons made with it (conflicts, subject comparisons, file differences). See "Comparing rules" below.

The readers were split by agent so that each file stays readable. Each one decides which of its agent's files it reads and returns an empty result for the others.

## Design

- **One record for every agent.** Each agent words verdicts differently (Codex `prompt`/`forbidden`, Gemini `ask_user`), so `Decision` has only allow/ask/deny. `pattern` stays as written, and `dialect` says whose syntax it is in. The patterns are not translated into one syntax, because the dialects don't map one-to-one (Claude's gitignore paths, Codex's command prefixes, Gemini's regular expressions, Cursor's `*.x`, which includes the bare domain).
- **`dialect` and `appliesTo` are separate.** A file in one agent's syntax may be applied by others, but only in part. Copilot and Cursor run the hooks of `.claude/settings.json`, but not its permission rules. Copilot applies the `tools` of `.claude/agents` and the `allowed-tools` of `.claude/skills` and `.claude/commands`. Each reader sets `appliesTo` per key, from the research note, instead of copying the classifier's `readBy`, which says only who reads the file. The exception is `.mcp.json`, which every reader applies as a whole, so `readBy` is used there.
- **Cursor's implicit rule for `.claude/agents`.** Cursor reads Claude's subagents but has no `tools` field, so a Claude subagent limited to `Read` still has every tool in Cursor. That rule isn't written anywhere: it is an implicit `*` that applies to Cursor only.
- **`Effect`: Permission or Availability.** Two kinds of lists look alike but mean different things. A subagent's `tools` says which tools exist for it at all (Availability). A skill's `allowed-tools` pre-approves tools while the skill runs and leaves the others available under the usual permissions (Permission). The plan called the second one "Approval". It was renamed to Permission because "a deny Approval" reads oddly.
- **`RuleStatus`.** A rule in a repository doesn't always apply as written.
  - NeedsTrust:
    - Claude's `allow` rules, `additionalDirectories` and hooks (its `ask` and `deny` rules apply right away).
    - Everything in Codex's `.codex` folder.
    - Gemini's project settings.
    - The hooks of Cursor and Copilot.
    - `.mcp.json`'s servers, which Claude asks each user about.
  - NoEffect:
    - Claude's `defaultMode` `auto` and `bypassPermissions`, ignored in project files since v2.1.257.
    - Codex's retired `approval_policy = "untrusted"`.
    - Gemini's `defaultApprovalMode` `yolo`, which is command line only.
    - A Codex custom agent's `sandbox_mode`, `approval_policy` and `mcp_servers`, which can't override the session.
    - Cursor's undocumented `cli.json`.
- **Implicit rules.** A missing field can be the widest grant, so it gets a rule of its own with `implicit = true`:
  - A subagent without `tools` (Claude, Gemini, Copilot) gets `*`.
  - Every Cursor subagent gets `*`, since Cursor has no such field.
  - Every Codex custom agent gets `*`, since it inherits the session and can only turn features off.
  - An empty `tools: []` gives an implicit `*` Deny: no tools.

  A skill or command without `allowed-tools` grants nothing, so it gets no rule.
- **Target from the tool name** (`toolTarget`). One table covers every agent's spelling, compared in lowercase:
  - Shell: Claude `Bash`, Gemini `run_shell_command` and its old class name `ShellTool`, Copilot `shell` and `execute`.
  - Network: `WebFetch`, `web_fetch`, `web`, `url`, `domain`.
  - Mcp: `mcp_*`/`mcp__*`, and Copilot's `server/tool`.
  - Agent: `Agent`, `Task`.
  - Skill: `Skill`, `activate_skill`.
  - Otherwise Tool.

  One table instead of one per agent: the names don't collide, and a shared format (`.agents/skills`) has no single dialect. Lists without tool names (sandbox paths, domains, MCP server names) get their target from the key.
- **Tool lists** (`toolList`) come as a YAML list, a comma string (`Read, Grep`) or a space-separated string (`Bash(git add *) Bash(git commit *)`). The string is split on commas and spaces outside parentheses, so `Bash(npm run test, npm run lint)` stays one rule.
- **Hooks come in two shapes** (`addHooks`). Claude, Codex and Gemini nest handlers: `{matcher, hooks: [{type, command, if}]}`. Cursor and Copilot write one handler per entry: `{command | bash | powershell, matcher}`. An entry with a `hooks` list is read as nested, and any other as a handler. A handler that runs nothing is skipped, which also skips non-hook keys that some files keep under `hooks`.
- **MCP servers** (`addMcpServers`): `url`, `httpUrl` or `serverUrl` make a remote server. Otherwise `command` and `args` are joined into one command line. `.vscode/mcp.json` names its list `servers`, the others `mcpServers`.
- **Ignore files** (`.cursorignore`, `.geminiignore`): each line is a File Deny, and a `!` line is an Allow that takes files back out. `.cursorindexingignore` is not read: it only keeps files out of the index.
- **Mode values are text.** `AgentMode::value` is a string so that one field holds `"plan"`, `true` and `["docker"]` alike (a non-string value is its JSON).
- **Nothing is assumed about a file's shape.** The files come from any repository. `valueAt` returns null for a missing key or a non-object, and entries of the wrong kind are skipped. Only a file that isn't valid in its format, or isn't an object, is `ok = false`.
- **Plugin files and links are skipped.** A plugin's settings and agents apply only once the plugin is installed, which the repository doesn't say. A symlink's recorded text is the path it points to.
- **Unread, not guessed.** `FilePermissions::unread` lists what a reader found but couldn't read: a Codex statement that isn't a literal call, a rule with an invalid argument, a Gemini rule without a decision. The page can then say that a file holds more than it shows.
- **Codex `.rules`** are read with `starlark_parser` (see `parsers/agents/starlark_parser.md`).
  - `prefix_rule` becomes a Shell rule whose pattern is its word list as JSON (`["gh","pr",["view","list"]]`): the same text as the Starlark list, with the alternatives kept.
  - A missing `decision` is `allow`, with a note. An unknown decision makes the call unread: Codex rejects it too.
  - `network_rule` becomes a Network rule on its host, and also takes `deny`.
  - `host_executable` becomes a mode: it says which absolute paths a command name's rules cover.
  - `match` and `not_match` are examples Codex checks at load time, so they are skipped.
  - Arguments without a name are reported, since every documented rule names them.
- **Gemini policies** (`[[rule]]` tables) are all NoEffect: loading is disabled in Gemini's docs and source.
  - One rule per tool, or per tool and `commandPrefix`, written `run_shell_command(git status)` as in Gemini's own `tools.allowed`.
  - `mcpName` with `toolName` gives Gemini's wildcard tool names (`mcp_github_delete_repo`, `mcp_github_*`, `mcp_*`).
  - A `deny` with no `commandPrefix`, `commandRegex` or `argsPattern` is Availability, since Gemini then hides the tool. Otherwise it is Permission.
  - `priority`, `modes`, `interactive`, `subagent` and the regular expressions go into the note. There's no field for them in the shared record, and nothing to settle while the rules have no effect.
  - A `[[rules]]` table (written in one docs page) is reported: the schema reads only `[[rule]]`.
- **Effects between files** (`combinePermissions`), applied once every file is read, since one file can change what another's records mean. Kept in core rather than the handler so that it can be tested without GitHub.
  - MCP servers turned off by a settings file: Claude's `disabledMcpjsonServers`, Copilot's `disabledMcpServers`, Gemini's `mcp.excluded`, Codex's `enabled = false`.
    - The match is by server name, and only by these keys, so a tool that happens to share a server's name doesn't turn the server off.
    - It only counts for the agents both records apply to. Claude's list turns a `.mcp.json` server off for Claude, not for Copilot.
    - `disabledFor` and `disabledBy` say for whom and by which setting. The server is not removed, because it is still declared.
  - `respectGeminiIgnore: false` makes `.geminiignore`'s rules NoEffect.
  - The page applies `disableAllHooks` to the agents named by that setting when showing findings and the matrix.
  - Not applied: Gemini's `mcp.allowed` (an allowlist, so the servers it leaves out are off), and Claude's `enabledMcpjsonServers` and `enableAllProjectMcpServers`, which decide what a user is asked about, not what is turned off.
- `mayDeclarePermissions` says which files the handler reads: those of the types a reader handles. Plugin files and symlinks are left out.
- **Both shapes of Codex's `network.domains`** are read, a table with `allow`/`deny` lists and a domain → `"allow"`/`"deny"` table, because the docs don't show the exact shape.

## Comparing rules

What stands out in a repository is rarely one rule. It is how rules relate: something denied for one agent and not another, or a rule that never applies because a stricter one covers it. Patterns stay as written (see above), so a second, comparable form is made for each rule: its `RuleSubject`. `combinePermissions` fills it in after the effects between files, then calls `compareRules`.

- **Subjects** (`ruleSubject`): one or more values, plus an action for files (`read`, `write`, or `""` for both) and network (`fetch`, `search`).
  - Shell: a command, with ` *` when it is a prefix. Claude's `Bash(git push:*)` and `Bash(git push *)`, Codex's `["git","push"]`, Gemini's `run_shell_command(git push)`, Copilot's `shell(git push:*)` and Cursor's `git push` all give `git push *`. Claude's `Bash(npm test)` stays exact. A bare shell tool (`Bash`) is `*`.
  - Codex alternatives give one value each: `["gh","pr",["view","list"]]` gives `gh pr view *` and `gh pr list *`. That is why `values` is a list. Over `MAX_SUBJECT_VALUES` (32) values, the rule isn't compared, rather than producing a huge list.
  - Files: `./.env`, `/.env` and `**/.env` all give `.env`, because in gitignore syntax a name without a slash matches at any depth. A bare `Read`, `Edit` or `Write` means every file (`*`), since Claude applies Read rules to Grep and Glob too. Other bare file tools (`Grep`) keep their name, so denying Grep doesn't cover Read.
  - Network: the host in lowercase, without `domain:`, the scheme or the path.
  - MCP: `server/tool`, from Claude's `mcp__s__t`, Gemini's `mcp_s_t` (split at the first `_`, so a server name with `_` is cut wrongly), Copilot's `s/t`, Cursor's `s:t`, and server names in lists (`s/*`).
  - An ignore file's `!` line gets no subject: it only takes files back out of the lines above, so it isn't an allow worth comparing.
- **Covering** (`subjectCovers`): equal values, `*`, a shell prefix that starts the other command at a word boundary (`git *` covers `git push *` but not `gitk`), a folder's `/**`, a `*.` host suffix, a server's `s/*`. A written or implicit `*` tool covers every target. An action covers its own and `""` covers both. Any other glob is only compared as text.
- **Conflicts** (`findRestrictions`): a rule that never applies, for some agents, because a stricter one covers it.
  - The stricter decision wins: deny over ask over allow. That is how Claude (deny, then ask, then allow), Codex (the most restrictive match) and Copilot decide. Gemini's priorities only matter in policies, which have no effect.
  - A tool list (Availability) is only covered by a deny: asking first is how listed tools work, not a conflict.
  - A subagent's, skill's or command's rule only covers rules in its own file. A whole-agent rule covers everything.
  - NoEffect rules take no part. A NeedsTrust allow covered by an active deny is still a conflict: once trusted, it still never applies.
  - Each agent gets its strictest cover. Agents with the same winner share one conflict. The search still checks every other candidate so `soleFor` identifies agents with just one full cover. The conflict list stops at `MAX_CONFLICTS` (500) and sets `conflictsCut`, while broad grants and restrictions are still checked.
  - A broad allow with a narrower deny (allow `git *`, deny `git push *`) is not a conflict: it is the usual way to carve something out, and both rules apply.
  - Only ask and deny rules are tried as the stricter rule. There are usually few, so the search stays fast in a repository with hundreds of skills.
- **Broad permissions** (`isBroadPermission`, `findRestrictions`) cover an entire target, all tools on one MCP server or a command with any arguments. A fixed subcommand such as `git status *` is narrower. Exclude implicit rules and tool availability because the finding describes explicit permission decisions.
  - Separate grants (allow) from restrictions (ask or deny) so a standalone restriction appears even when there is no matching grant. Keep only the agents where each decision survives. A deny can fully override an ask for some readers, and no decision outranks a deny.
  - Grants keep indexes of all narrower ask or deny rules within their scope. A rule like `git *` under a shell wildcard can be both an exception and a broad restriction in its own right. Keep that relationship so the page can count the exception and show the restriction once.
- **Subject comparisons** (`findComparisons`): what each of the repository's agents decides about one subject. The page's table is built from them.
  - Whole-agent rules are grouped by target and subject value. Then the other whole-agent rules that cover one of a group's rules are added (`addCoveringRules`). Claude's `Bash` deny thus joins the `rm -rf *` of a Codex rule, and Claude counts as denying it. Without that, Claude's cell would say "no rule" for something it denies. This was found while testing the page (version 4).
  - Every comparable subject is kept. Otherwise a broad grant could appear in Findings and be missing from the matrix, especially with just one agent.
  - "The repository's agents" (`RepoPermissions::agents`) are the agents a record applies to, limited to those the repository has files of their own for (`configured`, from `written_for`, passed by the handler).
    - Without that limit, a Claude-only repository showed three agents: Claude's settings hooks and `.claude/agents` are also read by Copilot and Cursor (n8n, December 2026). The page's agent chips use the same rule, so the tab and the summary agree.
    - Agents that only read a shared file (AGENTS.md, `.agents/skills`, `.mcp.json`) aren't counted either. A shared skill whose `allowed-tools` only Copilot applies is then left out of a repository without Copilot files, as in PostHog.
    - If no configured agent has a record (for example, Cursor files with no rules next to a `.mcp.json`), every agent a record applies to is kept, so the records still show.
    - Conflicts and file differences are limited to these agents too.
    - With one agent nothing differs, but its declared decisions still appear.
  - Version 3 had `differences` instead: only the groups that differ, without covering rules. The page then had to rebuild the groups that every agent denies alike, using exact matching only.
  - Each agent gets its strictest decision in the group, or `none`.
  - Groups are by exact value, so `.env` and `.env*` are different rows. Read and write are compared separately, as are fetch and search. If a general rule and a specific action name the same subject, the general rule participates in both rows. A general rule on its own keeps one row. Each alternative of a command is matched separately in the matrix.
- **File differences** (`findFileDifferences`): a subagent, skill or command file that gives its agents different rules, such as a `.claude/agents` file whose `tools` apply to Claude and Copilot while Cursor gets every tool. Agents are grouped by the exact rules they get from the file.
- **Why in core, not in the page:** the matching has many cases per agent, and tests in C++ keep them right. The page only groups and words the results.

## Limits

- `disallowedTools` with parentheses (`Bash(rm *)`) removes the whole tool in a Claude subagent, not only the commands named. It is kept as written, with a note.
- A Claude subagent's `permissionMode` is ignored when the main agent runs in `bypassPermissions`, `acceptEdits` or `auto`. That can't be known from the repository, so it is only a note.
- What a hook allows or blocks is in its script. Only the event, matcher, `if` rule and command are recorded.
- Codex MCP approval modes (`auto`, `prompt`, `writes`, `approve`) are kept as modes, not rules, because the docs don't define them.
- A Claude pattern applied by Copilot (from `.claude/skills` or `.claude/commands`) is kept in Claude's syntax. Whether Copilot matches it the same way is not documented.
- Not read: Copilot's `allowed_models.txt` and `copilot-setup-steps.yml` (no agent rules), Gemini and Codex skills and Gemini commands (no permission fields).
- Keys that are not about permissions are not read: `model`, `env`, `apiKeyHelper`, and others.
- Comparisons are approximate:
  - Claude's exact commands and Copilot's `shell(x)` without `:*` are taken as exact, Gemini's prefixes as word prefixes.
  - Globs in the middle of a pattern are compared as text.
  - Whether Copilot reads a Claude pattern the way Claude does is assumed, as above.
