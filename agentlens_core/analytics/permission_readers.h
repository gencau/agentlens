#pragma once

// Shared by the readers of each agent's files (permissions_<agent>.cpp) and by
// permissions.cpp, which calls them. Not for other code: use permissions.h.

#include "permissions.h"

#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// ---- Readers, one per agent ------------------------------------------------------------
// Each gives nothing for a file of its agent that it doesn't read.

FilePermissions readClaudePermissions(const ConfigFile& file, const std::string& text);
FilePermissions readCodexPermissions(const ConfigFile& file, const std::string& text);
FilePermissions readGeminiPermissions(const ConfigFile& file, const std::string& text);
FilePermissions readCursorPermissions(const ConfigFile& file, const std::string& text);
FilePermissions readCopilotPermissions(const ConfigFile& file, const std::string& text);

// Files in a format shared by several agents: .mcp.json, .agents/skills.
FilePermissions readSharedPermissions(const ConfigFile& file, const std::string& text);

// ---- Helpers ---------------------------------------------------------------------------

// The value at a dotted path, null if any part is missing or not an object. The files
// come from any repository, so nothing is assumed about their shape.
// {"tools": {"core": ["ls"]}} and "tools.core" -> ["ls"]
nlohmann::json valueAt(const nlohmann::json& document, const std::string& path);

// A value as text: a string as it is, anything else as JSON ("true", "[\"docker\"]").
std::string asText(const nlohmann::json& value);

// The strings of a JSON array, skipping anything else. Empty if it isn't an array.
std::vector<std::string> stringsOf(const nlohmann::json& list);

// The data of a JSON, TOML or YAML file, or a Markdown file's frontmatter, as an object.
// Null if the text isn't valid in its format or isn't an object.
nlohmann::json documentOf(const ConfigFile& file, const std::string& text);

// A result for a file that couldn't be parsed.
FilePermissions notParsed();

// Adds one rule per pattern, each a copy of base with that pattern. With
// targetFromPattern, the target comes from the pattern (toolTarget); otherwise it is base's.
void addRules(FilePermissions& result, const PermissionRule& base, const std::vector<std::string>& patterns,
              bool targetFromPattern);

// Adds a mode with key path if document has a value there.
void addMode(FilePermissions& result, const AgentMode& base, const nlohmann::json& document, const std::string& path);

// Adds a mode with this key and value, unless value is null.
void addModeValue(FilePermissions& result, const AgentMode& base, const std::string& key, const nlohmann::json& value);

// The hooks of a "hooks" object: event -> list of entries. An entry is either Claude's
// {"matcher", "hooks": [{"type", "command", "if"}]} or a single handler, as Cursor and
// Copilot write it: {"command" (or "bash", "powershell", "url"), "matcher"}.
void addHooks(FilePermissions& result, const HookCheck& base, const nlohmann::json& hooks);

// The MCP servers of a name -> settings object: {"command", "args"} or {"url"} ("httpUrl",
// "serverUrl").
void addMcpServers(FilePermissions& result, const McpServer& base, const nlohmann::json& servers);

// One rule per line of a gitignore-style file (.cursorignore, .geminiignore): a Deny on
// the files, or an Allow for a "!" line, which takes files back out. Comments and blank
// lines are skipped.
void addIgnoreLines(FilePermissions& result, const PermissionRule& base, const std::string& text);

// The rules of a subagent's "tools" list, or one implicit "*" rule when it has none.
// An empty list gives an implicit "*" Deny: no tools at all.
void addSubagentTools(FilePermissions& result, const PermissionRule& base, const nlohmann::json& tools,
                      const std::string& missingNote);
