# Agent permission formats: what repository files say an agent may, must ask, or must not do

Purpose: the factual basis for normalizing permission rules into records of the form {agent, source file, decision allow|ask|deny, target tool|shell|file|mcp|network, pattern as written}, plus whole-agent modes (sandbox, approval policy, default permission mode, network access).
Researched: 2026-12-26. Sources are vendor docs and vendor source code only. Each section names the doc version, date or commit that was read.
Scope: files committed to a repository. User-level, managed (enterprise) and command-line settings are named only to say what a repository cannot see.

Two facts about the sources changed during this research and affect the rest of the note:

- **Cursor.** Every `cursor.com/docs/...` URL tried returns `308` to `docs.grok.com/build/...`. Those pages call the product "Grok Build", but they still document `.cursor/` paths, and their URL slugs still contain "cursor" (for example `customize-cursor`, `cursor-router`). The Cursor CLI permissions page (`cursor.com/docs/cli/reference/permissions`) now redirects to the permissions page of a new terminal client (`grok`), which uses `.grok/config.toml`. `.cursor/cli.json` is no longer documented anywhere I could find. In this note, "Cursor" means the editor, now called the "Agents Window", together with the legacy `cursor-agent` CLI. The new `grok` terminal client is covered briefly because it reads project files.
- **Codex.** `developers.openai.com/codex/...` returns `308` to `learn.chatgpt.com/docs/...` (an OpenAI domain). The redirect targets were read.

## Comparison

| Agent | Repo files that declare permissions | Verdicts | Pattern syntax | Whole-agent modes (repo-settable?) | Missing-field default | Blocking hooks |
|---|---|---|---|---|---|---|
| Claude Code | `.claude/settings.json` (shared), `.claude/settings.local.json` (personal), `.mcp.json` (servers only), subagent, skill and command frontmatter | `allow`, `ask`, `deny` | `Tool` or `Tool(specifier)`. Bash: glob, `*` anywhere, `:*` as a trailing-only alias. Read/Edit: gitignore. `WebFetch(domain:...)`. `mcp__server__tool`. `Agent(name)` | `permissions.defaultMode` (`default`/`manual`, `acceptEdits`, `plan`, `auto`, `dontAsk`, `bypassPermissions`; `auto` and `bypassPermissions` are ignored from project files), `sandbox.*` (yes, from project files) | Subagent without `tools` inherits all tools. Skill `allowed-tools` pre-approves and does not restrict | Yes. Exit 2, or JSON `permissionDecision` `allow`/`deny`/`ask`/`defer`. The handler `if` field shows a permission-rule pattern |
| OpenAI Codex CLI | `.codex/config.toml`, `.codex/rules/*.rules` (Starlark), `.codex/hooks.json`, `.codex/agents/*.toml`. All need a trusted project | `allow`, `prompt`, `forbidden`. `network_rule` also accepts `deny`, read as `forbidden` | `prefix_rule(pattern=[...])`: ordered argv tokens, where a nested list holds alternatives, prefix match, no globs. `network_rule(host, protocol)`: exact host, no wildcards. Profile domains: `*.x`, `**.x`, `*` | `approval_policy`, `sandbox_mode`, `sandbox_workspace_write.network_access`, `default_permissions` profiles, `web_search` (all settable from project config) | `decision` defaults to `allow`. A custom agent cannot override sandbox, approval or MCP; it inherits them | Yes. Exit 2, `permissionDecision: "deny"`, or legacy `decision: "block"`. Each hook needs hash trust |
| Gemini CLI | `.gemini/settings.json` (`tools.*`, `mcp.*`, `mcpServers.*.trust/includeTools/excludeTools`), `.gemini/policies/*.toml` (**loading disabled in the current release**), `.geminiignore` (not recognized by AgentLens), subagent frontmatter | `allow`, `deny`, `ask_user`, with an integer `priority` from 0 to 999 | `toolName` (`*`, `mcp_*`, `mcp_server_*`), `mcpName`, `commandPrefix` (string prefix), `commandRegex`/`argsPattern` (RE2 over JSON args). Settings: `run_shell_command(prefix)` | `general.defaultApprovalMode` (`default`, `auto_edit`, `plan`; `yolo` from the CLI only), `tools.sandbox`, `tools.sandboxNetworkAccess` | Subagent without `tools` inherits all tools. A rule without `modes` applies in all modes | Yes. Exit 2, or JSON `decision: "deny"` (alias `block`). Project hooks are fingerprinted |
| Cursor (Agents Window, legacy `cursor-agent`) | `.cursor/permissions.json`, `.cursor/sandbox.json` (**not recognized by AgentLens**), `.cursorignore`, `.cursor/hooks.json`, subagent `readonly`. `.cursor/cli.json` is no longer documented | Allowlists only (`terminalAllowlist`, `mcpAllowlist`). `autoRun` holds advisory `allow_instructions`/`block_instructions`. Sandbox network: `allow`, `deny`, `default` | Terminal: case-sensitive word-boundary prefix, plus `cmd:argsGlob`. MCP: `server:tool` with `*`. Network: exact host, `*.x` (includes apex), CIDR. Ignore: gitignore | Run mode (Auto-review, Allowlist, Run Everything) is set in the app only. `sandbox.json` `type` and `networkPolicy` are repo-settable | Subagent inherits all parent tools. No `tools` field, only `readonly` | Yes. Exit 2, or JSON `permission: "deny"`/`"ask"`/`"allow"`. Permission hooks fail closed on bad JSON |
| GitHub Copilot (CLI, VS Code, cloud agent) | `.github/copilot/settings.json` (only `deniedUrls`, `disabledMcpServers`, `disabledSkills`, `hooks`, `disableAllHooks` bear on permissions), `.github/hooks/*.json`, `.github/agents/*.agent.md` `tools`, skill `allowed-tools`, `.github/prompts/*.prompt.md` `tools` (Local harness only), `.github/allowed_models.txt` (not recognized), possibly `.vscode/settings.json` (not recognized) | Repo: deny-only lists, plus allow lists (skill `allowed-tools`). Managed only: `allow`/`ask`/`deny`. VS Code: `true`/`false`, where `false` means ask | CLI: `shell(git:*)`, `write(path)`, `url(host)`, `Server(tool)`. Managed: `Shell(git push *)`, `Read(glob)`, `Domain(...)`. Agent `tools`: aliases, `server/tool`, `server/*` | CLI permission mode, sandbox and allow-all are user, managed or CLI only. Cloud agent firewall is repo/org settings UI only | Agent without `tools` gets all tools. `tools: []` gets none. Skill `allowed-tools` auto-allows | Yes. Exit 2 denies for `preToolUse`/`permissionRequest`. JSON `permissionDecision` `allow`/`deny`/`ask` (`ask` becomes `deny` in the cloud) |

## Claude Code

Docs read 2026-12-26. The pages carry no date. They reference Claude Code up to v2.1.353. Main pages: [permissions](https://code.claude.com/docs/en/permissions), [settings](https://code.claude.com/docs/en/settings), [settings reference](https://code.claude.com/docs/en/settings-reference), [subagents](https://code.claude.com/docs/en/sub-agents), [skills](https://code.claude.com/docs/en/skills), [hooks](https://code.claude.com/docs/en/hooks).

### 1. Repository files

- `.claude/settings.json`: the "Shared project" scope. "In a git repository, commit it so teammates get it." ([settings](https://code.claude.com/docs/en/settings))
- `.claude/settings.local.json`: personal. Claude Code adds `**/.claude/settings.local.json` to the global git excludes the first time it writes the file. A file created by hand must be gitignored by hand. It is read from the git repository root. ([settings](https://code.claude.com/docs/en/settings))
- `.mcp.json`: declares servers only. Whether a server may start is decided by `enableAllProjectMcpServers`, `enabledMcpjsonServers` and `disabledMcpjsonServers`, which can be set in any settings file. ([settings reference](https://code.claude.com/docs/en/settings-reference))
- Subagents `.claude/agents/**/*.md`: `tools`, `disallowedTools`, `permissionMode`, `mcpServers`, `hooks`, `model`. ([subagents](https://code.claude.com/docs/en/sub-agents))
- Skills `.claude/skills/<name>/SKILL.md` and commands `.claude/commands/*.md`: `allowed-tools`, `disallowed-tools`, `hooks`, `model`, `disable-model-invocation`. "Custom commands have been merged into skills. Your existing `.claude/commands/` files keep working." ([skills](https://code.claude.com/docs/en/skills))
- `.claudeignore` "has no effect". Its entries should become `Read` deny rules. ([permissions](https://code.claude.com/docs/en/permissions))

### 2. Format

`permissions` keys: `allow`, `ask`, `deny`, `additionalDirectories`, `defaultMode`, `disableBypassPermissionsMode`, `blockReadsOutsideWorkingDirectories`, `blockWritesOutsideWorkingDirectories`. `disableAutoMode` is a top-level key. ([settings reference](https://code.claude.com/docs/en/settings-reference))

```json
{
  "permissions": {
    "allow": ["Bash(npm run lint)", "Bash(npm run test *)"],
    "deny": ["Read(./.env)", "Read(./.env.*)"]
  }
}
```

Rule format: "`Tool` or `Tool(specifier)`" ([permissions](https://code.claude.com/docs/en/permissions)).

- **Bash.** `Bash(npm run build)` matches the exact command. "A `*` in a Bash rule matches any text, including spaces." `Bash(ls *)` requires a space after `ls`, so it does not match `lsof`. It also matches bare `ls`. `Bash(ls*)` matches `lsof`. "The `:*` suffix is an equivalent way to write a trailing wildcard". It is "only recognized at the end of a pattern". Elsewhere the colon is literal. `Bash(command:rm *)` style is ignored with a warning. Compound commands (`&&`, `||`, `;`, `|`, `|&`, `&`, newline) need every subcommand to be allowed. Deny and ask rules also apply inside `$(...)`. Wrappers such as `timeout`, `nice` and `nohup` are stripped before matching. `npx` and `docker exec` are not. The docs say Bash rules are not a security boundary.
- **Read/Edit paths (gitignore syntax).** `//path` is absolute. `~/path` is relative to home. `/path` is relative to the settings source, which for project settings means `<primary working directory>/path`. `path` or `./path` is relative to the current directory. "A pattern like `/Users/alice/file` isn't an absolute path." A bare filename matches at any depth (`Read(.env)` = `Read(**/.env)`). `Edit(src/**)` as an allow rule matches only `<cwd>/src`. As a deny or ask rule it matches `src` at any depth. A deny or ask pattern starting with `!` is a gitignore negation. Path rules on `Grep(...)`, `Glob(...)` and `Write(...)` "don't match". Use `Read`/`Edit`.
- **WebFetch.** `WebFetch(domain:example.com)` matches that host only. `domain:*.example.com` matches subdomains but not the apex. `domain:*` matches every domain. A bare `WebFetch` in deny removes the tool.
- **MCP.** `mcp__<server>__<tool>`. `mcp__puppeteer__*` or `mcp__puppeteer` matches the whole server. An allow glob must have a literal prefix. An unanchored allow glob (`"*"`, `"mcp__*"`) "is skipped". Deny globs can be unanchored. Parameter deny rules exist from v2.1.352: `"mcp__github__create_pull_request(repo:acme-private*)"`.
- **Subagents.** `Agent(Explore)`, `Agent(my-custom-agent)`, `Agent(model:opus)`. Deny and ask rules accept tool-name globs (`"*"`, `"mcp__*"`).

Sandbox keys, all settable from any file: `sandbox.enabled`, `autoAllowBashIfSandboxed`, `excludedCommands`, `allowUnsandboxedCommands`, `failIfUnavailable`, `network.allowedDomains`, `network.deniedDomains`, `network.allowUnixSockets`, `network.allowLocalBinding`, `filesystem.allowWrite`, `denyWrite`, `denyRead`, `allowRead`, `ask`. Some keys are managed only: `sandbox.network.allowManagedDomainsOnly`, `sandbox.filesystem.allowManagedReadPathsOnly`, `sandbox.bwrapPath`. ([settings reference](https://code.claude.com/docs/en/settings-reference))

Subagent frontmatter example ([subagents](https://code.claude.com/docs/en/sub-agents)):

```yaml
---
name: code-reviewer
description: Reviews code for quality and best practices
tools: Read, Glob, Grep
model: sonnet
---
```

Skill example ([skills](https://code.claude.com/docs/en/skills)):

```yaml
---
name: commit
description: Stage and commit the current changes
disable-model-invocation: true
allowed-tools: Bash(git add *) Bash(git commit *) Bash(git status *)
---
```

### 3. Whole-agent modes

`permissions.defaultMode` ([permissions](https://code.claude.com/docs/en/permissions)):

- `default`: "Prompts before most edits, shell commands, and network requests". `manual` is an alias.
- `acceptEdits`: auto-accepts file edits and common filesystem commands in the working directories.
- `plan`: read and explore only.
- `auto`: a background classifier checks actions instead of routine prompts.
- `dontAsk`: "Auto-denies every call that would otherwise prompt". Pre-approved tools still run.
- `bypassPermissions`: "Skips permission prompts", except for actions no mode auto-approves.

Important for repo analysis: "`permissions.defaultMode` values `auto` and `bypassPermissions` don't take effect from project or local settings". Before v2.1.257, `bypassPermissions` took effect from any file. ([settings](https://code.claude.com/docs/en/settings)). The sandbox (`sandbox.enabled`) and `additionalDirectories` can be set from a project file.

### 4. Precedence

- Rule order: "Rules are evaluated in order: deny, then ask, then allow. The first match in that order determines the outcome, and rule specificity doesn't change the order." ([permissions](https://code.claude.com/docs/en/permissions))
- Scopes, highest first: managed, `--settings`, project local, shared project, user. List keys such as `permissions.allow` "combine" across files instead of overriding. A deny at any level wins. ([settings](https://code.claude.com/docs/en/settings))
- Trust: "`permissions.allow` rules, `permissions.additionalDirectories`, `extraKnownMarketplaces`, and most `env` values apply only after each teammate trusts the folder." "`deny` and `ask` rules apply right away." ([settings](https://code.claude.com/docs/en/settings))
- Managed only: `allowManagedPermissionRulesOnly`, `allowManagedMcpServersOnly`, `allowManagedHooksOnly`.

### 5. Missing fields

- Subagent `tools` omitted: inherits "every tool available to subagents". `disallowedTools` is applied first. A tool listed in both is removed. A `disallowedTools` entry with a specifier, such as `Bash(git push *)`, "removes the whole tool". ([subagents](https://code.claude.com/docs/en/sub-agents))
- Subagent `permissionMode` is ignored when the parent runs in `bypassPermissions`, `acceptEdits` or auto. It is also ignored for plugin subagents. A subagent's `bypassPermissions` does not escalate a `default` parent.
- Skill/command `allowed-tools` **pre-approves and does not restrict**: "Claude can still call tools that aren't listed, under your permission settings." The grant lasts for the invoking turn. "A project skill's `allowed-tools` applies even in a `-p` run in a folder you've never trusted." `disallowed-tools` denies listed tools while the skill is active. ([skills](https://code.claude.com/docs/en/skills))

### 6. Hooks

- Config shape: `hooks` → event → `[{ "matcher": ..., "hooks": [{ "type": "command", "command": ... }] }]`. Types: `command`, `http`, `mcp_tool`, `prompt`, `agent` (agent is experimental). ([hooks](https://code.claude.com/docs/en/hooks))
- Matcher: `*`, `""` or omitted matches everything. A value made only of letters, digits, `_`, `-`, spaces, `,` and `|` is an exact name or list. Anything else is an unanchored JS regex. `mcp__memory` alone matches nothing; write `mcp__memory__.*`.
- The `if` field holds one permission rule (`"Bash(git *)"`, `"Edit(*.ts)"`) and filters a handler on tool events. **It is the one place where the hook config itself states a command or path pattern.**
- Events that can block with exit 2 include `PreToolUse`, `UserPromptSubmit`, `Stop`, `SubagentStop`, `ConfigChange`, `PreCompact` and others. `PermissionRequest` blocks through `decision.behavior: "deny"`.
- PreToolUse JSON `hookSpecificOutput.permissionDecision`: `"allow"`, `"deny"`, `"ask"`, `"defer"` (`defer` needs `-p`). "Deny and ask rules are still evaluated regardless of what the hook returns." When several hooks disagree: `deny` > `defer` > `ask` > `allow`.
- Locations: all settings files, plugin `hooks/hooks.json`, skill frontmatter, subagent frontmatter. Project subagent hooks run only after the workspace trust dialog.

## OpenAI Codex CLI

Docs read 2026-12-26 at `learn.chatgpt.com/docs/...`, reached by redirect from `developers.openai.com/codex/...`. The pages carry no date. Source read at [openai/codex@57b4f222](https://github.com/openai/codex/tree/57b4f222c3bfeef192c998d28e20a769d102f86e) (committed 2026-12-27T02:42Z).

### 1. Repository files

- `.codex/config.toml`: project config. "Codex loads project `.codex/` layers only when you trust the project." Files are applied "from the project root down to your current working directory (closest wins; trusted projects only)". ([config basics](https://learn.chatgpt.com/docs/config-file/config-basic))
- `.codex/rules/*.rules`: "Project-local rules under `<repo>/.codex/rules/` load only when the project `.codex/` layer is trusted." **Marked "Rules are experimental and may change."** ([rules](https://learn.chatgpt.com/docs/agent-configuration/rules))
- `.codex/hooks.json`, or inline `[hooks]` in `config.toml` ([hooks](https://learn.chatgpt.com/docs/hooks)).
- `.codex/agents/*.toml`: custom agents ([subagents](https://learn.chatgpt.com/docs/agent-configuration/subagents)).
- Skills: `.agents/skills/<name>/SKILL.md` from the current directory up to the repo root. SKILL.md has only `name` and `description`. The sidecar `agents/openai.yaml` has `policy.allow_implicit_invocation` and `dependencies.tools`. There is no allowed-tools field. ([skills](https://learn.chatgpt.com/docs/build-skills))

### 2. Format

**`.rules` (Starlark).** Builtins, from the [execpolicy README](https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy/README.md) and [parser.rs](https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy/src/parser.rs):

```starlark
prefix_rule(
    pattern = ["gh", "pr", "view"],
    decision = "prompt",
    justification = "Viewing PRs is allowed with approval",
    match = ["gh pr view 7888", "gh pr view --repo openai/codex"],
    not_match = ["gh pr --repo openai/codex view 7888"],
)
```

- `pattern` (required, non-empty): ordered argv tokens. Each element is a literal or a list of alternatives, for example `["view", "list"]`. Matching is against the argument vector "like what `execvp(3)` receives". It is a token-prefix match with no globs. It is case-exact unless `canonical_matching = True` (source; Unicode caseless matching).
- `decision`: `allow` | `prompt` | `forbidden`. **Default `allow`.** Source enum: `Decision::parse` accepts only these three strings. An internal `prompt-user` variant ("Requires a fresh human decision") exists but cannot be written in a rule file ([decision.rs](https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy-rules/src/decision.rs)).
- `justification`: optional and non-empty. `match`/`not_match` are examples checked at load time.
- `host_executable(name = "git", paths = ["/usr/bin/git", ...])` limits the fallback from an absolute path to basename rules. (Documented in the README only.)
- `network_rule(host = ..., protocol = ..., decision = ..., justification = ...)`: **source only, not in the docs page.** `protocol` is one of `http`, `https` (aliases `https_connect`, `http-connect`), `socks5_tcp`, `socks5_udp`. `decision` accepts `allow`, `prompt`, `forbidden`, and `deny`, which is read as `forbidden`. The host must be a specific host: "wildcards are not allowed", with no scheme or path, and a port is dropped ([rule.rs](https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy-rules/src/rule.rs)). Test example from the source: `network_rule(host="api.github.com", protocol="https", decision="allow")`.
- Shell wrappers: for `bash -lc`/`sh -c` scripts that are "a linear chain of plain words joined by `&&`, `||`, `;`, or `|`", each command is checked separately and the most restrictive result wins. Scripts with redirection, substitution, variables, wildcards or control flow are matched as one `["bash", "-lc", "<script>"]` invocation. ([rules](https://learn.chatgpt.com/docs/agent-configuration/rules))

**`config.toml` permission keys** ([config reference](https://learn.chatgpt.com/docs/config-file/config-reference)):

- `approval_policy`: `on-request`, `never`, or `{ granular = { sandbox_approval, rules, mcp_elicitations, request_permissions, skill_approval } }` (booleans; categories set to false are auto-rejected). `on-failure` is deprecated. **`untrusted` is "no longer support[ed]"** and "can prevent either client from starting" ([approvals & security](https://learn.chatgpt.com/docs/agent-approvals-security)). Old repos may still contain it.
- `approvals_reviewer`: `user` | `auto_review`.
- `sandbox_mode`: `read-only` | `workspace-write` | `danger-full-access`.
- `[sandbox_workspace_write]`: `network_access` (bool), `writable_roots` (array), `exclude_tmpdir_env_var`, `exclude_slash_tmp`.
- `default_permissions` plus `[permissions.<name>]`: built-ins are `:read-only`, `:workspace`, `:danger-full-access`. Keys are `extends`, `filesystem` (path or token → `"read"`/`"write"`/`"deny"`) and `network` (`enabled`, `mode` = `limited`/`full`, `domains` = allow/deny with exact host, `*.example.com` for subdomains only, `**.example.com` for apex plus subdomains, or `*`; deny wins). Domain rules apply only when `features.network_proxy` (experimental) or managed networking starts the proxy. "Don't combine with `sandbox_mode` or `[sandbox_workspace_write]`."
- `[mcp_servers.<id>]`: `enabled`, `required`, `enabled_tools` (allow list), `disabled_tools` (deny list, applied after `enabled_tools`), `default_tools_approval_mode` and `tools.<tool>.approval_mode` = `auto` | `prompt` | `writes` | `approve`. The docs do not define the four approval values.
- `web_search`: `disabled` | `cached` | `indexed` | `live`. Default `cached`.
- Keys ignored in project config: `openai_base_url`, `chatgpt_base_url`, `model_provider(s)`, `notify`, `profile`, `profiles`, `otel`, and a few others. Sandbox and approval keys are not on that list, so they appear settable from a repo. That is an inference from the list, not stated.

**Custom agent TOML** ([subagents](https://learn.chatgpt.com/docs/agent-configuration/subagents)): required `name`, `description`, `developer_instructions`. Optional model keys. Capability reduction through `features.shell_tool = false`, `features.apps`, `features.plugins` and so on, plus `skills.*`. "`sandbox_mode`, `approval_policy`, `model_provider`, and `mcp_servers` don't override the parent configuration when placed in a custom agent file."

### 3. Whole-agent modes

- `workspace-write` with `on-request` is the recommended "Auto" preset for version-controlled folders. `read-only` is recommended otherwise. Network is "Off by default" in `workspace-write`. `.git`, `.agents`, `.codex` and `.aws` stay read-only inside writable roots. ([approvals & security](https://learn.chatgpt.com/docs/agent-approvals-security))
- `--yolo` = `--dangerously-bypass-approvals-and-sandbox` (CLI only).

### 4. Precedence

- Rules: "forbidden > prompt > allow". All matching rules count, and the strictest decision wins. There is no priority field.
- Config, highest first: CLI flags, project `.codex/config.toml`, `--profile` file, user `~/.codex/config.toml`, cloud-managed defaults, `/etc/codex/config.toml`, built-ins. Managed `requirements.toml` "constrain[s] behavior" outside this ranking. ([config basics](https://learn.chatgpt.com/docs/config-file/config-basic))
- `projects.<path>.trust_level = "untrusted"` in user config makes Codex skip project config, hooks and rules.

### 5. Missing fields

- `prefix_rule` without `decision` means `allow`.
- A custom agent inherits sandbox, approval, MCP servers and skills from the parent turn. A file cannot narrow sandbox or approval: "Instructions telling an agent to avoid edits don't create a separate read-only sandbox."
- `enabled_tools` absent: presumably all of the server's tools. Not stated explicitly.

### 6. Hooks

- Locations: `/etc/codex/hooks.json`, `~/.codex/hooks.json`, trusted-project `.codex/hooks.json`, inline `[hooks]`. "Hooks are enabled by default". `[features] hooks = false` turns them off. "Non-managed hooks must be reviewed and trusted before they run". Trust is recorded per hook hash. ([hooks](https://learn.chatgpt.com/docs/hooks))
- Blocking: `PreToolUse` (deny, or rewrite through `updatedInput`), `PermissionRequest` (`decision.behavior`), `UserPromptSubmit`. Signals are exit `2` with stderr, `hookSpecificOutput.permissionDecision: "deny"`, or legacy `decision: "block"`.
- Matcher: a regex on the tool name (`Bash`, `apply_patch`, `mcp__filesystem__read_file`). For `apply_patch` it also accepts `Edit`/`Write`. The config shows only which tools are hooked, not what is blocked.

```toml
[[hooks.PreToolUse]]
matcher = "^Bash$"

[[hooks.PreToolUse.hooks]]
type = "command"
command = '/usr/bin/python3 "$(git rev-parse --show-toplevel)/.codex/hooks/pre_tool_use_policy.py"'
```

## Gemini CLI

Docs and source read at [google-gemini/gemini-cli@65067659](https://github.com/google-gemini/gemini-cli/tree/65067659da4db7a7f354379b7aa118b3cf2b749a) (committed 2026-12-24). Main docs: [policy-engine.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/reference/policy-engine.md), [configuration.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/reference/configuration.md).

### 1. Repository files

- `.gemini/settings.json`: project settings. They are **ignored in an untrusted folder** ([trusted-folders.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/trusted-folders.md)).
- `.gemini/policies/*.toml`: the Workspace tier. **The docs say: "The Workspace tier (project-level policies) is currently non-functional. Defining policies in a workspace's `.gemini/policies` directory will not have any effect."** ([issue #18186](https://github.com/google-gemini/gemini-cli/issues/18186)). The source agrees: `export let disableWorkspacePolicies = true;` ("Temporary flag to disable workspace level policies altogether") in [packages/cli/src/config/policy.ts](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/cli/src/config/policy.ts). When enabled, the source also requires folder trust and an integrity check.
- `.geminiignore`: gitignore conventions. A leading `/` anchors to the file's directory, and `!` negates. It excludes files "from tools that support this feature" ([gemini-ignore.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/gemini-ignore.md)). `context.fileFiltering.respectGeminiIgnore` defaults to `true`.
- Subagents `.gemini/agents/*.md`: `tools`, `mcpServers`, `model` ([subagents.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/core/subagents.md)).
- Commands `.gemini/commands/*.toml`: only `prompt` and `description`, so no permission fields. A `!{...}` shell injection prompts for confirmation ([custom-commands.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/custom-commands.md)).
- Skills `.gemini/skills/` or `.agents/skills/`. The docs list no permission fields ([skills.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/skills.md)).
- Sandbox customization files: `.gemini/sandbox-macos-<profile>.sb`, `.gemini/sandbox.Dockerfile`, `.gemini/sandbox.bashrc` ([sandbox.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/sandbox.md)).

### 2. Format

**Policy TOML** (schema `PolicyRuleSchema` in [toml-loader.ts](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/core/src/policy/toml-loader.ts)): the table is `[[rule]]`. Fields: `toolName` (string or array), `subagent`, `mcpName`, `argsPattern`, `commandPrefix` (string or array), `commandRegex`, `decision`, `priority` (integer 0–999, **required**), `modes`, `interactive`, `toolAnnotations`, `allowRedirection`, `allowCommandSubstitution`, `denyMessage`. Snake_case aliases are deprecated. The file also has `[[safety_checker]]` tables.

```toml
[[rule]]
toolName = "run_shell_command"
commandPrefix = "git"
decision = "ask_user"
priority = 100
```

- Decisions: `allow`, `deny`, `ask_user`. `ask_user` "In non-interactive mode ... is treated as `deny`." A `deny` without `argsPattern` removes the tool from the model's view.
- `toolName` wildcards: `*`, `mcp_server_*`, `mcp_*_toolName`, `mcp_*`. Recommended for MCP: `mcpName` plus a plain `toolName`. `mcpName = "*"` matches all servers. Server names must not contain `_`.
- `commandPrefix`: "Matches if the `command` argument starts with the given string" (plain string prefix, no word boundary stated). `commandRegex` and `argsPattern` are RE2, tested against a stable JSON string of the arguments. Redirection and command substitution force a prompt unless `allowRedirection`/`allowCommandSubstitution` is set.
- A subagent name can be used as `toolName`, which governs invoking that agent.
- Docs inconsistencies: [subagents.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/core/subagents.md) shows `[[rules]]` and `action = "allow"`, but the schema accepts only `[[rule]]` and `decision`. The policy doc shows rules with only `mcpName`, while the schema declares `toolName` required. I did not confirm whether a preprocessing step fills it in.

**Settings keys** ([configuration.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/reference/configuration.md)):

- `tools.core`: an allowlist of built-in tools. The source adds a `*` deny just below it, in non-plan modes.
- `tools.allowed`: "Tool names that bypass the confirmation dialog", for example `"run_shell_command(git)"`. The source turns `name(args)` into a shell prefix rule and adds a narrowing deny for that shell tool ([policy/config.ts](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/core/src/policy/config.ts)).
- `tools.confirmationRequired`: always ask. It takes precedence over `allowed` and `core`.
- `tools.exclude`: "Tool names to exclude from discovery". Deprecated in favour of policy `deny`.
- `mcp.allowed` and `mcp.excluded` (server names). `mcpServers.<name>.trust` ("bypass all tool call confirmations"), `includeTools` (allowlist), `excludeTools` (wins over `includeTools`).
- Older flat keys (`coreTools`, `excludeTools` at top level) are not in the current docs. I did not find a migration map for them in `packages/cli/src/config/settings.ts` at this commit, so I cannot say whether they are still read.
- Source mapping of these settings to policy priorities (all in the User tier, 4.x): `mcp.excluded` 4.9 > `tools.exclude` 4.4 > `confirmationRequired` 4.35 > `tools.allowed` 4.3 > `tools.core` 4.25 > trusted MCP server 4.2 > `mcp.allowed` 4.1.

**Subagent** `tools`: a list with wildcards `*`, `mcp_*`, `mcp_server_*`. "If omitted, it inherits all tools from the parent session."

### 3. Whole-agent modes

- `general.defaultApprovalMode`: `"default"`, `"auto_edit"`, `"plan"`. "YOLO mode ... can only be enabled via command line". Policy `modes` uses different spellings: `default`, `autoEdit`, `plan`, `yolo` (source enum `ApprovalMode`).
- `tools.sandbox` (bool, profile path, or `docker`/`podman`/`lxc`/...), `tools.sandboxAllowedPaths`, `tools.sandboxNetworkAccess` (default `false`), `security.toolSandboxing`. The macOS Seatbelt profile is chosen with the `SEATBELT_PROFILE` env var (default `permissive-open`).
- `security.disableYoloMode`, `security.disableAlwaysAllow`, `security.enablePermanentToolApproval`, `security.folderTrust.enabled`.

### 4. Precedence

- Policy: the highest priority wins. `final_priority = tier_base + priority/1000`. Source tiers: Default 1, Extension 2, Workspace 3, User 4, Admin 5. The docs contradict themselves: the tier table matches the source, but the worked examples and the admin text use 2/3/4. Extensions may not contribute `allow` or YOLO rules (source).
- Settings files: system defaults < user < project < system settings (override). Admin policies live in OS directories, which must be root-owned.
- Folder trust: [trusted-folders.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/trusted-folders.md) says the feature is "**disabled by default**", while configuration.md gives `security.folderTrust.enabled` a default of `true`. This is unresolved in the docs.

### 5. Missing fields

- Rule without `modes`: applies in all modes. Without `interactive`: applies in both interactive and headless runs. Without `argsPattern`: matches every call to the tool.
- Default policies allow read-only tools. Write tools and `run_shell_command` default to `ask_user`.
- Subagent without `tools`: inherits all tools.

### 6. Hooks

- Configured under `hooks` in `.gemini/settings.json`. `BeforeTool` and `AfterTool` matchers are regexes on the tool name. Lifecycle matchers are exact strings. ([hooks/index.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/hooks/index.md))
- Blocking: exit `2` ("System Block", stderr is the reason) or exit 0 with JSON `decision: "deny"` (alias `"block"`). Applies to `BeforeTool`, `BeforeAgent`, `BeforeModel`, `AfterModel` and `AfterTool` (which hides the result) ([hooks/reference.md](https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/hooks/reference.md)).
- Project hooks are fingerprinted. A changed hook is treated as new and untrusted.

## Cursor (Agents Window and legacy `cursor-agent`), now documented as "Grok Build"

Docs read 2026-12-26 at `docs.grok.com/build/...`, reached by `308` from `cursor.com/docs/...`. The pages carry no dates. Version markers on the pages: Grok Build 3.5 (May 22, 2026), 3.6, 3.23 (Oct 1, 2026), 3.32.

### 1. Repository files

- `.cursor/permissions.json`: "Commit it so teammates get the same rules." ([permissions reference](https://docs.grok.com/build/agents-window/reference/permissions.md))
- `.cursor/sandbox.json`: per-repo sandbox. It has priority over `~/.cursor/sandbox.json`. "The per-repo `<workspace>/.cursor/sandbox.json` works in every build", including the legacy CLI. ([sandbox reference](https://docs.grok.com/build/agents-window/reference/sandbox.md)). **AgentLens does not recognize this file.**
- `.cursorignore`: gitignore syntax. `.cursorindexingignore` is mentioned as an Agents Window feature but its format is not described ([ignore file](https://docs.grok.com/build/agents-window/reference/ignore-file.md)).
- `.cursor/hooks.json` ([hooks](https://docs.grok.com/build/agents-window/hooks.md)). Claude Code hooks from `.claude/settings.json`/`.local.json` are also loaded when "Include Third-Party Plugins, Skills, and Other Configs" is on (default on) ([third-party hooks](https://docs.grok.com/build/agents-window/reference/third-party-hooks.md)).
- Subagents `.cursor/agents/`, also read from `.claude/agents/` and `.grok/agents/` ([subagents](https://docs.grok.com/build/agents-window/subagents.md)).
- Skills `.cursor/skills/` and `.agents/skills/`, plus `.claude/skills/` and `.codex/skills/` for compatibility ([skills](https://docs.grok.com/build/agents-window/skills.md)).
- `.cursor/environment.json`: cloud agent image and scripts only. No permission keys. Network egress for cloud agents is set in the dashboard ([configuration in code](https://docs.grok.com/build/agents-window/cloud-agent/configuration-in-code.md), [cloud security/network](https://docs.grok.com/build/agents-window/cloud-agent/security-network.md)).
- `.cursor/cli.json`: **no current page documents it.** The old CLI permissions URL now redirects to the `grok` terminal UI permissions page.
- The new `grok` terminal UI reads project `.grok/config.toml` (which "only contributes `[mcp_servers]`, `[plugins]`, and `[permission]`"), `.grok/sandbox.toml`, `.grok/agents/`, `.grok/hooks/*.json` and `.grok/skills/` ([settings reference](https://docs.grok.com/build/settings/reference.md), [TUI permissions](https://docs.grok.com/build/features/permissions.md)). **AgentLens does not recognize any of these.**

### 2. Format

**`permissions.json`** ([reference](https://docs.grok.com/build/agents-window/reference/permissions.md)). Accepts JSONC. Unknown keys are ignored.

- `terminalAllowlist` (string[]): "Each entry is a command or command prefix." Matching is case-sensitive prefix matching on word boundaries: `git` matches `git status` but not `gitk`. `npm:install*` separates the base command from an argument glob.
- `mcpAllowlist` (string[]): `server:tool`, case-insensitive. `*` matches a whole part, and glob `*` also works inside names (`list_*`). Entries without `:` are ignored. Examples: `my-server:*`, `*:my_tool`, `*:*`.
- `autoRun.allow_instructions` and `autoRun.block_instructions` (string[]): natural-language guidance for the Auto-review classifier. The docs call it "steering, not enforcement".
- **There is no deny key**: "There is no deny or blocklist key for commands or tools."

**`sandbox.json`** ([reference](https://docs.grok.com/build/agents-window/reference/sandbox.md)):

```json
{
  "networkPolicy": {
    "default": "deny",
    "allow": ["registry.npmjs.org", "pypi.org", "*.githubusercontent.com"],
    "deny": ["*.internal.corp.example.com"]
  },
  "additionalReadonlyPaths": ["/opt/shared/design-tokens"]
}
```

- `type`: `"workspace_readwrite"` (default), `"workspace_readonly"`, `"insecure_none"`.
- Path keys: `additionalReadwritePaths`, `additionalReadonlyPaths`, `readBoundary` (`"system"` default or `"workspace"`), `additionalReadPaths`, `disableTmpWrite`, `privateTmp`, `enableSharedBuildCache`.
- `networkPolicy.default`: `"allow"` or `"deny"` (default `"deny"`). Patterns are an exact domain, `*.example.com` ("including `example.com` itself", unlike Claude and Codex), or CIDR. "Deny always beats allow." URL paths are ignored. Private and metadata IPs are blocked by default.

**`.cursorignore`**: gitignore syntax (`*`, `**`, `?`, `!`, `#`). Files in `.gitignore` plus a long built-in default list (lockfiles, `.env*`, binaries, `node_modules/`, ...) are also ignored. Warning: "The terminal and MCP server tools used by Agent cannot block access to code governed by `.cursorignore`."

**Subagent fields**: `name`, `description`, `model` (`inherit` default), `readonly` ("no file edits, no state-changing shell commands"), `is_background`. **There is no `tools` field.**

**Skill fields**: `name`, `description`, `paths`, `disable-model-invocation`, `icon`, `color`, `metadata`. **There is no `allowed-tools` field.**

**`grok` terminal UI `[permission]`** (project or user): `allow`/`deny`/`ask` arrays such as `Bash(git *)`, `Read(src/**)`, `Edit(**/*.rs)`, `MCPTool(server__*)`, or `rules = [{ action, tool, pattern }]` with `action` = `allow`|`deny`|`ask` and `tool` = `any`|`bash`|`edit`|`read`|`grep`|`mcp`|`webfetch`. "Evaluation order: deny > ask > allow." ([settings reference](https://docs.grok.com/build/settings/reference.md))

### 3. Whole-agent modes

- Run mode is set in "Settings > Agents > Approvals & Execution" (no file): **Auto-review** (default since v3.6), **Allowlist**, **Run Everything**. "Ask Every Time" is deprecated (v3.5). Cloud agents do not use run modes. ([run modes](https://docs.grok.com/build/agents-window/agent/security/run-modes.md))
- Repo-visible parts are `sandbox.json` `type`, `networkPolicy` and `readBoundary`.
- Protected paths are always write-protected, including `.cursor/*.json`, `.claude/*.json`, `.vscode/**`, `.git/hooks/**`, `.git/config` and `.cursorignore`.
- Cloud agent network modes ("Allow all", "Default + allowlist", "Allowlist only") are dashboard only.
- `grok` TUI: `[ui] permission_mode` (`ask`, `auto`, `always-approve`) is user or managed config only, "not project `.grok/config.toml`". `[sandbox] profile` (`off` default, `workspace`, `read-only`, `strict`).

### 4. Precedence

- `permissions.json`: team admin > `permissions.json` (user and repo arrays concatenated) > IDE settings. "A key defined in `permissions.json` replaces the IDE allowlist for that type entirely." A key present but empty means an empty allowlist. The file takes effect only in Auto-review, Allowlist or Run Everything.
- `sandbox.json`: per-user < per-repo < team-admin < hardcoded. Paths are unioned, network deny lists are unioned, `"deny"` default wins, and restrictive booleans win.
- Known issue, from the vendor forum (not docs, so unverified): reports from 2026 say project-level `.cursor/permissions.json` allowlists were not applied. This is noted only as a caution against trusting the file's effect.

### 5. Missing fields

- No `permissions.json`, or no key in it: the IDE allowlist is used.
- `sandbox.json` fields fall back to the defaults above. A missing `networkPolicy.default` means `"deny"`.
- Subagents "inherit all tools from the parent, including MCP tools". `readonly` defaults to `false`.

### 6. Hooks

- `.cursor/hooks.json`, `{"version": 1, "hooks": { "<event>": [{ "command": ..., "matcher": ..., "failClosed": ... }] } }`. Agent events include `preToolUse`, `beforeShellExecution`, `beforeMCPExecution`, `beforeReadFile`, `subagentStart` and `beforeSubmitPrompt`. Tab events: `beforeTabFileRead`. ([hooks](https://docs.grok.com/build/agents-window/hooks.md))
- Blocking: exit `2` = `permission: "deny"`. JSON `permission`: `"allow"`, `"deny"`, `"ask"`. For permission hooks, invalid JSON blocks the action (fail-closed). Other failures fail open unless `failClosed: true`.
- Matcher: a regex. For `beforeShellExecution` it is tested against the full command string, for example `"curl|wget|nc"`. So the config can show which commands a hook inspects, but not the decision.
- "Project hooks run in any trusted workspace". Cloud agents run project hooks.

## GitHub Copilot (Copilot CLI, VS Code agent, cloud agent)

GitHub docs read 2026-12-26 through `docs.github.com/api/article/body` (markdown of the live pages; no page dates). VS Code docs are dated 12/15/2026.

### 1. Repository files

- `.github/copilot/settings.json` (committed) and `.github/copilot/settings.local.json` ("Add this file to `.gitignore`"). "Only the keys listed ... are supported at the repository level. Any other keys ... are silently ignored." Keys that bear on permissions:

  | Key | Merge | Meaning |
  |---|---|---|
  | `deniedUrls` | Union, "repository can add entries, never remove" | URLs or domains blocked |
  | `disabledMcpServers` | Union | MCP servers configured but not started |
  | `disabledSkills` | Union | Skills discovered but not loaded |
  | `hooks` | Merged | Hook definitions |
  | `disableAllHooks` | Repository takes precedence | Disable all hooks |
  | `respectGitignore` | Tighten-only | Exclude gitignored files from the `@` picker |

  `allowedUrls`, `sandbox`, `permissions` and `defaultPermissionMode` are **not** repo-settable. ([CLI config dir reference](https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-config-dir-reference))
- The CLI "also reads `.claude/settings.json` and `.claude/settings.local.json` for the shared cross-tool subset", such as `disableAllHooks`, `enabledPlugins` and `hooks` (same page).
- `.github/allowed_models.txt`: a model allowlist of globs plus `fallback:` (same page). **Not recognized by AgentLens.**
- `.github/hooks/*.json`: CLI, VS Code (Copilot harness) and cloud agent ([hooks reference](https://docs.github.com/en/copilot/reference/hooks-configuration)).
- `.github/agents/*.agent.md` or `*.md`, and `.claude/agents/*.md` ([custom agents configuration](https://docs.github.com/en/copilot/reference/custom-agents-configuration), [VS Code agent file reference](https://code.visualstudio.com/docs/agents/reference/custom-agent-file-reference)). `.chatmode.md` "should be renamed to `.agent.md`".
- Skills `.github/skills/`, `.agents/skills/`, `.claude/skills/`, and commands `.claude/commands/*.md` (CLI) ([CLI command reference](https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-command-reference)).
- `.github/prompts/*.prompt.md`: "Prompt files run only in Local sessions". The Local harness "is deprecated and will be removed in February 2027" ([VS Code prompt files](https://code.visualstudio.com/docs/copilot/customization/prompt-files)).
- `.github/workflows/copilot-setup-steps.yml`: a single `copilot-setup-steps` job. Its `permissions:` apply to the setup job's token, because "Copilot will be given its own token for its operations." It holds no agent permission rules ([environment](https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/customize-cloud-agent/customize-the-agent-environment)).
- `.vscode/settings.json`: may hold `chat.tools.*` and `chat.agent.sandbox.*` settings. See section 3 for what is known about scope. **Not recognized by AgentLens.**

### 2. Format

**CLI tool patterns** (flags only: `--allow-tool`, `--deny-tool`) ([CLI command reference](https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-command-reference#tool-permission-patterns)):

| Kind | Examples |
|---|---|
| `shell` | `shell(git push)`, `shell(git:*)`, `shell` |
| `read` | `read`, `read(.env)` |
| `write` | `write`, `write(src/*.ts)` |
| `url` | `url(github.com)`, `url(https://*.api.com)` |
| `memory` | `memory` |
| SERVER-NAME | `MyMCP(create_issue)`, `MyMCP` |

- "`shell(git:*)` matches `git push` and `git pull` but does not match `gitea`."
- `--deny-tool='write(secret.txt)'` is an "exact or trailing-path-segment match; no glob support yet". This contradicts the `write(src/*.ts)` example in the same table.

**Managed-only rules** (`permissions.deny/ask/allow` in managed settings, not repo files): `Shell(...)`/`Bash(...)` with `git push *` for a prefix and otherwise exact text, `PowerShell(...)`, `Read(...)` (globs; `/` = workspace root, `~/`, `./`), `Edit(...)`/`Write(...)`, `Domain(...)`. Also `limitTo` (a closed domain list).

**Custom agent `tools`**: aliases `execute` (`shell`, `Bash`, `powershell`), `read`, `edit` (`Write`, `MultiEdit`, ...), `search`, `agent` (`Task`), `web`, `todo`, plus `server/tool`, `server/*` and `extension/tool`. "All unrecognized tool names are ignored." Other permission-relevant agent fields: `mcp-servers` (cloud and CLI; "Not used in VS Code"), `hooks` (agent-scoped), `model`, `target` (`vscode`|`github-copilot`), `disable-model-invocation`, `user-invocable`. `infer` is retired.

**Skill `allowed-tools`** (CLI): "tools that are automatically allowed when the skill is active. Use `"*"` for all tools." Commands in `.claude/commands/` also accept `allowed-tools`.

**Prompt file `tools`** (VS Code Local): "If a given tool is not available when running the prompt, it is ignored."

### 3. Whole-agent modes

- CLI: `defaultPermissionMode` is `"manual"` | `"assisted"` | `"allow-all"` (user setting; a managed `permissions.defaultMode` wins). `sandbox.enabled` and `sandbox.userPolicy.*` are user settings. `--allow-all`/`--yolo` and `--available-tools`/`--excluded-tools` are flags. None of these is repo-settable. ([config dir reference](https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-config-dir-reference))
- VS Code: `chat.defaultConfiguration` = `{ "mode": "interactive"|"plan"|"autopilot", "approvals": "manual"|"assisted"|"allowAll" }` for the Copilot harness. `chat.permissions.default` = `default`|`autoApprove`|`autopilot` (Local harness, deprecated). Sandbox: `chat.agent.sandbox.enabled` (`off` default), `.network.allowedDomains`, `.network.deniedDomains` ("Denied domains take precedence"), `.fileSystem.userConfiguredPaths` ([VS Code AI settings](https://code.visualstudio.com/docs/agents/reference/ai-settings)).
- VS Code `chat.tools.terminal.autoApprove`: keys are prefixes or `/regex/`. The value `true` means auto-approve. **`false` means "asks for confirmation rather than blocking it"**, so map it to ask, not deny. Scope: "Copilot rules belong in User settings, not Workspace settings". The Local harness "applies Workspace rules" ([VS Code approvals](https://code.visualstudio.com/docs/agents/run/approvals)). The docs do not state the scope of `chat.tools.edits.autoApprove`, `chat.tools.urls.autoApprove` or the sandbox keys. Whether they are honoured from `.vscode/settings.json` is unverified.
- Cloud agent firewall: "managed from the 'Internet access' settings tab" at org or repo level. It is **not in a repo file**. Domain entries include subdomains. URL entries are limited to scheme, host and path ([firewall](https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/customize-cloud-agent/customize-the-agent-firewall)). Cloud agent MCP servers are also set in repository settings, not files.

### 4. Precedence

- CLI settings, later overriding earlier: defaults, MDM, user, repository, local, environment, flags. Repo lists such as `deniedUrls` can only add. Managed `disableBypassPermissionsMode: "disable"` always wins.
- "Deny rules always take precedence over allow rules, even when `--allow-all` is set."
- Managed rules: deny > ask > allow. `deny`/`ask` are unioned across managed sources, and `allow` is intersected.
- `model`, `effortLevel` and `contextTier` from the repo apply only when the directory is trusted.

### 5. Missing fields

- Agent `tools` omitted or `["*"]`: all tools. `[]`: no tools. A list: only those tools.
- Skill `allowed-tools` omitted: nothing is auto-allowed, and normal prompting applies (inferred from "automatically allowed").
- Prompt file `tools` omitted: falls back to the custom agent's tools, then to the agent defaults.

### 6. Hooks

- `{"version": 1, "hooks": {"preToolUse": [{"type": "command", "bash": ..., "timeoutSec": 30}]}}`. Sources are combined, and all entries run ([hooks reference](https://docs.github.com/en/copilot/reference/hooks-configuration)).
- `preToolUse` JSON `permissionDecision`: `"allow"`, `"deny"`, `"ask"`. In the cloud agent, `"ask"` is treated as `"deny"`. Any hook returning `deny` blocks the call.
- Exit `2` denies for `preToolUse` and `permissionRequest`. Other non-zero exits are fail-closed for `preToolUse` only. Timeouts are fail-open for every event.
- `permissionRequest` returns `behavior: "allow"|"deny"` and short-circuits the permission flow.
- Matchers: regex on some events (`permissionRequest` on `toolName`, `subagentStart`, `notification`). PascalCase `PreToolUse` uses Claude matcher semantics. The camelCase `preToolUse` table lists no matcher.
- VS Code reads `.github/hooks/*.json`, inline `hooks` in `.github/copilot/settings*.json`, and `.claude/settings*.json`. "repository hooks require a trusted working folder" ([VS Code hooks](https://code.visualstudio.com/docs/agent-customization/hooks)).

## Gaps for AgentLens

**Recognized paths that the docs no longer describe, or describe as inactive:**

- `.cursor/cli.json`: no current doc. The Cursor CLI permissions URL redirects to the `grok` TUI (`.grok/config.toml`).
- `.gemini/policies/*.toml`: documented, but loading is disabled in docs and source (`disableWorkspacePolicies = true`). Rules found there have no effect today.
- `.codex/skills`: not in the skills docs. Source references `$CODEX_HOME/skills` (user level). A repo `.codex/skills/` appears only in tests. Cursor docs do say Cursor loads `.codex/skills/`.
- `.github/chatmodes/*.chatmode.md`: legacy. Rename to `.agent.md`.
- `.github/prompts/*.prompt.md`: VS Code Local harness only, deprecated, removal planned February 2027.
- `.github/copilot/settings.json`: documented, but holds no allow or ask rules. Only deny-type lists and hooks.
- `.claude/commands`: still works, but "merged into skills".

**Documented permission files that AgentLens does not recognize:**

- `.cursor/sandbox.json` (Cursor network and filesystem sandbox; repo-level, committed).
- `.grok/config.toml` `[permission]`, `.grok/sandbox.toml`, `.grok/agents/`, `.grok/hooks/*.json`, `.grok/skills/` (Grok Build TUI; also read by the Agents Window when third-party imports are on).
- `.geminiignore` (Gemini). Also `.gemini/sandbox-macos-*.sb` and `.gemini/sandbox.Dockerfile` (sandbox profiles).
- `.github/allowed_models.txt` (Copilot CLI model allowlist).
- `.vscode/settings.json` `chat.tools.*` and `chat.agent.sandbox.*` (honoured for the Local harness at least; Copilot terminal rules are user-only).
- `.agents/skills/*/agents/openai.yaml` (Codex skill policy and dependencies; no permission verdicts).
- Read-by gaps in `config_types.cpp`: Copilot CLI and VS Code read hooks from `.claude/settings.json` and `.claude/settings.local.json`, but the rule lists only Claude and Cursor as readers.

**Only visible outside the repository:**

- Claude: user and managed settings, `--settings`, `--allowedTools`/`--disallowedTools`, `--permission-mode`. `auto` and `bypassPermissions` modes come only from user or managed settings.
- Codex: `~/.codex/config.toml`, `~/.codex/rules/default.rules` (TUI approvals are written there), `requirements.toml`, `projects.<path>.trust_level`, `--yolo`, `-a`, `--sandbox`.
- Gemini: user and admin policies (`~/.gemini/policies`, OS admin directories), `--yolo`/`--approval-mode`, `--allowed-tools`/`--exclude-tools` flags, `trustedFolders.json`.
- Cursor: run mode, the IDE allowlist, team dashboard controls, cloud agent network and secrets.
- Copilot: `~/.copilot/settings.json` (`allowedUrls`, sandbox, mode), `permissions-config.json`, managed `permissions`, all CLI flags, cloud firewall and MCP in repo/org settings.

**Rules expressed only in code:**

- Hook scripts in all five agents. The config shows the event and matcher (and, for Claude, the `if` rule), never the verdict. Cursor `beforeShellExecution` matchers and Claude `if` fields come closest to stating a pattern.
- Codex `.rules` are Starlark. A static parser must handle `prefix_rule`, `network_rule` and `host_executable` calls, nested alternative lists and default arguments. Arbitrary Starlark (variables, loops) would need evaluation. I did not check whether the dialect allows that.
- Gemini `argsPattern`/`commandRegex` are RE2 over JSON, so the "pattern as written" is a regex, not a command.
- Cursor `autoRun` instructions are natural language. They are advisory, not verdicts.

**Points for the normalized record:**

- Verdict vocabularies differ: `ask` = Codex `prompt` = Gemini `ask_user` = VS Code `false` (ask, not deny). `deny` = Codex `forbidden` = Codex `network_rule` `deny`.
- Cursor repo files have no ask or deny for commands. Copilot repo files have no allow or ask rules except skill `allowed-tools`.
- Two different kinds of list exist:
    - Availability lists only restrict which tools exist: Claude, Gemini and Copilot agent `tools`, Codex `enabled_tools`, Gemini `includeTools`/`tools.core`, Copilot prompt `tools`. They do not pre-approve.
    - Approval lists pre-approve: Claude and Copilot skill `allowed-tools`, Gemini `tools.allowed`, Cursor allowlists, Gemini MCP `trust`.
  A single allow verdict would merge the two. A field such as `effect: availability|approval` may be needed.
- Gemini rules carry `priority`, `modes`, `interactive` and `subagent` conditions, which other agents lack.
- Shell pattern semantics differ:
    - Claude: string glob with a word boundary after a space.
    - Codex: argv token prefix with alternatives.
    - Gemini: raw string prefix or RE2.
    - Cursor: word-boundary prefix plus `:argsGlob`.
    - Copilot: `:*` stem, or `cmd *`.
  Store the pattern as written plus a `syntax` tag instead of normalizing.
- Wildcard-subdomain semantics differ: Claude `*.x` excludes the apex, Cursor `*.x` includes it, Codex uses `**.x` for apex plus subdomains, and Copilot firewall domains include subdomains implicitly.

## Sources

Claude Code (read 2026-12-26; pages reference up to v2.1.353):

- https://code.claude.com/docs/en/permissions
- https://code.claude.com/docs/en/settings
- https://code.claude.com/docs/en/settings-reference
- https://code.claude.com/docs/en/sub-agents
- https://code.claude.com/docs/en/skills
- https://code.claude.com/docs/en/hooks

OpenAI Codex (docs redirect from developers.openai.com to learn.chatgpt.com; source commit 57b4f222c3bfeef192c998d28e20a769d102f86e):

- https://learn.chatgpt.com/docs/agent-configuration/rules
- https://learn.chatgpt.com/docs/config-file/config-reference
- https://learn.chatgpt.com/docs/config-file/config-basic
- https://learn.chatgpt.com/docs/agent-approvals-security
- https://learn.chatgpt.com/docs/agent-configuration/subagents
- https://learn.chatgpt.com/docs/hooks
- https://learn.chatgpt.com/docs/build-skills
- https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy/README.md
- https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy/src/parser.rs
- https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy-rules/src/decision.rs
- https://github.com/openai/codex/blob/57b4f222c3bfeef192c998d28e20a769d102f86e/codex-rs/execpolicy-rules/src/rule.rs

Gemini CLI (commit 65067659da4db7a7f354379b7aa118b3cf2b749a, 2026-12-24):

- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/reference/policy-engine.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/reference/configuration.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/core/subagents.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/trusted-folders.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/gemini-ignore.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/custom-commands.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/skills.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/cli/sandbox.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/hooks/index.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/docs/hooks/reference.md
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/core/src/policy/toml-loader.ts
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/core/src/policy/config.ts
- https://github.com/google-gemini/gemini-cli/blob/65067659da4db7a7f354379b7aa118b3cf2b749a/packages/cli/src/config/policy.ts
- https://github.com/google-gemini/gemini-cli/issues/18186

Cursor / Grok Build (cursor.com/docs/* returns 308 to docs.grok.com/build/*):

- https://docs.grok.com/build/agents-window/reference/permissions.md
- https://docs.grok.com/build/agents-window/reference/sandbox.md
- https://docs.grok.com/build/agents-window/reference/ignore-file.md
- https://docs.grok.com/build/agents-window/agent/security/run-modes.md
- https://docs.grok.com/build/agents-window/hooks.md
- https://docs.grok.com/build/agents-window/reference/third-party-hooks.md
- https://docs.grok.com/build/agents-window/subagents.md
- https://docs.grok.com/build/agents-window/skills.md
- https://docs.grok.com/build/agents-window/customize-cursor.md
- https://docs.grok.com/build/agents-window/cloud-agent/configuration-in-code.md
- https://docs.grok.com/build/agents-window/cloud-agent/security-network.md
- https://docs.grok.com/build/settings/reference.md
- https://docs.grok.com/build/features/permissions.md
- https://docs.grok.com/build/features/sandbox.md

GitHub Copilot and VS Code (VS Code pages dated 12/15/2026):

- https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-config-dir-reference
- https://docs.github.com/en/copilot/reference/copilot-cli-reference/cli-command-reference
- https://docs.github.com/en/copilot/how-tos/copilot-cli/use-copilot-cli/allowing-tools
- https://docs.github.com/en/copilot/how-tos/copilot-cli/set-up-copilot-cli/configure-copilot-cli
- https://docs.github.com/en/copilot/reference/hooks-configuration
- https://docs.github.com/en/copilot/reference/custom-agents-configuration
- https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/customize-cloud-agent/customize-the-agent-firewall
- https://docs.github.com/en/copilot/how-tos/copilot-on-github/customize-copilot/customize-cloud-agent/customize-the-agent-environment
- https://code.visualstudio.com/docs/agents/run/approvals
- https://code.visualstudio.com/docs/agents/reference/ai-settings
- https://code.visualstudio.com/docs/agents/reference/custom-agent-file-reference
- https://code.visualstudio.com/docs/copilot/customization/custom-agents
- https://code.visualstudio.com/docs/copilot/customization/prompt-files
- https://code.visualstudio.com/docs/agent-customization/hooks
- https://code.visualstudio.com/docs/agents/reference/hooks-reference

Pages that could not be fetched:

- `https://learn.chatgpt.com/docs/agent-configuration/config-reference` and `.../skills` (404). The working URLs above were used instead.
- `https://code.visualstudio.com/docs/agents/run/sandboxing` (404). Sandbox keys were taken from the AI settings reference. The scope of each key is not verified.
