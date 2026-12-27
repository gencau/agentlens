# config_data (config_data.h, config_data.cpp)

One entry point for the data a configuration file declares, whatever its format: `readConfigData(path, text)` picks the parser from the extension (`dataFormatOf`) and returns the data as `nlohmann::json`. Markdown files give their frontmatter, JSON, TOML and YAML files their whole content.

## Design

- **Why the `parsers` folder.** It was `json/` and held only the GitHub tree reader. Analysing commands, subagents, skills, settings, hooks and MCP files (planned December 2026: what the agent is allowed to do, files shared between agents, co-evolution with the files they reference) needs their frontmatter and their JSON, TOML and YAML content. All the parsers live together in agentlens_core, so both the CLI and the server can use them.
- **Everything comes out as `nlohmann::json`.** The project already uses it everywhere (snapshots, replies), and one tree type means an analysis reads `data["tools"]` the same way whether the file was YAML frontmatter, JSON or TOML. yaml-cpp and toml++ stay hidden in the parsers' `.cpp` files (linked `PRIVATE`), so no other code depends on them.
- **The format comes from the extension alone**, not from the config type: the same type can be Markdown or TOML (Claude commands vs Gemini commands, Claude subagents vs Codex subagents). `.md` and `.mdc` are Markdown, `.json`, `.toml`, `.yml`/`.yaml` their format. Everything else is `None`: Codex `.rules` files are Starlark code, `.cursorignore` is a list of patterns, `.cursorrules` is plain text.
- **`ok` is never false for Markdown.** A file without frontmatter is normal, and a frontmatter that isn't YAML is still read line by line (see `frontmatter.md`). For JSON, TOML and YAML, `ok` false means the file doesn't parse, which an analysis may want to report.
