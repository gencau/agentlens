# json_parser (json_parser.h, json_parser.cpp)

Reads GitHub's tree listing (`parseFilesFromJson`, `GitHubTreeFile`), local JSON files (`getJson`), and configuration files written in JSON (`parseJson`).

## Design

- **`parseJson` accepts comments and trailing commas.** VS Code's files (`.vscode/mcp.json`, settings) are JSONC, and people write the agents' JSON the same way. nlohmann reads comments (its `ignore_comments` option) but version 3.12 has no option for trailing commas, so on a first failure the text is parsed again without the commas just before a `}` or `]` (`withoutTrailingCommas`), skipping strings and comments so a `,]` inside a URL is kept.
- **No exceptions for invalid files**: `parse` is called with `allow_exceptions` false, and the "discarded" value it gives instead becomes nullopt.
- The file was `json/parser.h` until December 2026, when the folder became `parsers/` for the YAML and TOML parsers too (see `config_data.md`).
