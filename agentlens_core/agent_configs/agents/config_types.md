# config_types (config_types.h, config_types.cpp)

Classifies a repository's files as agent configuration from their paths alone: each file gets a `ConfigType` plus the agents it is written for (`writtenFor`) and read by (`readBy`). It covers Claude Code, Codex, Gemini CLI, GitHub Copilot and Cursor. `config_files` calls `classifyConfigs` for local folders, `main.cpp` and the server call it for GitHub trees, and the server stores the result in snapshots.

## Design

- **Source of the rules.** The tables (`nameRules`, `folderRules`, `manifestFolders`, `pluginRules`) come from each agent's own documentation as of December 2026. Cursor's docs have moved to docs.grok.com/build, where the Cursor editor is called the "Agents Window".
- **Paths only, no contents.** We only see paths, never what a file contains, so some kinds of configuration can't be told apart. The rules below follow from that.
  - Claude and Gemini hooks live inside their `settings.json`, and Codex and Gemini MCP servers live inside their settings file. Those files are classified as `Settings` (the `ConfigType` comment says that Settings can also hold hooks).
  - `.codex/rules/*.rules` and `.gemini/policies/*.toml` are command permission policies, not instructions. They are classified as `Settings`, not `Rule`.
- **`Plugin` means "inside a plugin", whatever the file is.** Every file inside a Claude Code, Codex or Copilot plugin, or a Gemini CLI extension, is `Plugin`. Those files are packaged to be installed in other projects, so they are not this project's own configuration. The agents read each other's plugin formats, so the formats are not told apart either.
- **`writtenFor` vs `readBy`** (`ClassifiedConfig`, `NameRule`, `FolderRule`). `writtenFor` is the agent whose format the file is. It is 0 for a shared format that belongs to no single agent, such as `AGENTS.md`, `.agents/skills` or `.mcp.json`. `readBy` is every agent that loads the file and always includes `writtenFor`. For example, Copilot CLI also reads `.claude/commands`.
- **`Agents` is a bit set.** There is one bit per agent, so a single value can hold several agents. `agentNameList` follows the bit order, which is why `agentNames` always returns names in that order.
- **`AGENTS.md`.** Claude is not in its `readBy`: Claude Code reads `AGENTS.md` only when there is no `CLAUDE.md`, and a path-only rule can't express that.
- **`.mcp.json` is a shared format.** Claude reads it at the repository root and Copilot CLI reads it too. The rule matches it anywhere, like every name rule.
- **`.claude/settings*.json` is read by Copilot and Cursor** because those files also hold hooks, and both run Claude's hooks (Copilot CLI and VS Code since 2026; Copilot was added in `CLASSIFICATION_VERSION` 3). Copilot CLI also reads a few other keys from them, such as `disableAllHooks` and `enabledPlugins`.
- **Permission files added in `CLASSIFICATION_VERSION` 3**, from the research in `methods/agent-permission-formats.md`: `.cursor/sandbox.json` (Cursor's per-repository sandbox: file access and network allow/deny lists), `.geminiignore` (files Gemini's tools leave out, gitignore syntax, matched anywhere like `.cursorignore`) and `.github/allowed_models.txt` (the models Copilot CLI may use).
- **Not recognized, on purpose:**
  - `.grok/` (`config.toml`, `sandbox.toml`, `agents/`, `hooks/`, `skills/`): the files of "Grok Build", the name Cursor's docs now use. Whether it is a new agent or Cursor renamed isn't clear yet, and tracking it would mean a sixth agent on the page. Revisit when that is settled.
  - `.vscode/settings.json`: it can hold Copilot's `chat.tools.*` approvals and sandbox settings, but most repositories have it for unrelated editor settings, and a path-only rule would count every one as agent configuration.
  - Gemini's sandbox profiles (`.gemini/sandbox-macos-*.sb`, `.gemini/sandbox.Dockerfile`) and Codex's skill sidecar (`agents/openai.yaml`): they hold no permission rules.
- **Legacy or inactive paths are kept**: `.cursor/cli.json` (no longer documented), `.gemini/policies` (loading disabled in Gemini CLI for now), `.github/chatmodes` (renamed to `.agent.md`) and `.github/prompts` (VS Code's deprecated Local harness). Repositories still commit them, so they count as configuration; the permissions analysis marks what they declare as having no effect.
- **`.cursor/rules` uses the `.mdc` suffix** because Cursor ignores `.md` files in that folder. Inside a plugin, `pluginRules` accepts both `.mdc` and `.md` under `rules`.
- **Folder rules match anywhere** (`isInFolder`). The agents also read configuration from a project's subfolders, so `packages/web/.claude/agents/x.md` matches `.claude/agents`. Plugin rules are the exception (`isInPluginFolder`): their folder must sit directly under the plugin root. In a plugin at `my-plugin`, `my-plugin/commands/review.md` matches but `my-plugin/docs/commands/review.md` does not.
- **Plugin roots are found before anything else is classified** (`classifyConfigs` -> `findPluginRoots`). A plugin contains files that would otherwise match other rules. Inside a plugin, the plugin's layout takes priority (`classifyOne` with `pluginRoots`), so the plugin's own `GEMINI.md` or `.mcp.json` is part of the plugin rather than the project's configuration. That is also why classification needs the whole list of paths at once.
- **A plugin's agents come from its manifests** (`addManifest`). A plugin with both `.claude-plugin` and `.codex-plugin` manifests is written for, and read by, the union of both. `pluginRules` therefore leaves the agent columns at 0.
- **A plain `plugin.json` needs more evidence** (`findPluginRoots`, `hasPluginFiles`). A bare `plugin.json` is the shared "Agent Plugins" format, but other projects use the same file name, Grafana plugins for example, and we can't open the file to check. So it counts as a plugin root only when its folder also holds plugin files, such as `skills/<name>/SKILL.md`. The `plugin.json` itself doesn't count as evidence.
- **`CLASSIFICATION_VERSION`.** Raise it whenever a rule change alters how any file is classified, whether its type or its agents. Snapshots saved under another version are classified again the next time the repository is analyzed.
  - History: version 2 made `.mcp.json` a shared format (Claude and Copilot CLI) instead of Claude's own.

## Gotchas

- Order matters in `classifyOne`. Name rules are checked before folder rules, and the first match wins. A file name added to `nameRules` takes priority over any folder rule.
- If you change a rule and forget to raise `CLASSIFICATION_VERSION`, old snapshots keep their stale classification.
- Adding an agent means adding a new bit in `namespace Agent` and a matching entry in `agentNameList`, at the right position. Agent names are written into snapshot JSON (`agentFromString` reads them back), so don't rename existing agents.
