# toml_parser (toml_parser.h, toml_parser.cpp)

Parses TOML with toml++ and converts it to `nlohmann::json`. Used for Codex (`config.toml`, subagents), Gemini commands and policies.

## Design

- **toml++** (version 3.5.2): a C++17 TOML library that follows the TOML spec, used header-only. TOML has nested and dotted tables, arrays of tables and multi-line strings (Gemini command prompts), too much to read by hand reliably.
- **Dates and times become ISO 8601 strings** as toml++ writes them, since JSON has no date type. Infinity and NaN become `"inf"`, `"-inf"` and `"nan"`.
- **No size limits of its own.** TOML has no aliases, so a document's size follows its text, and toml++ already limits nesting (256 levels).
- Invalid TOML (including a table defined twice) is nullopt. toml++ reports errors by throwing `toml::parse_error`, which the parser catches.
