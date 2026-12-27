#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <nlohmann/json.hpp>

// The data a configuration file declares, whatever its format, as JSON: a Markdown file's
// frontmatter, or the whole content of a JSON, TOML or YAML file.

// Where a file's data is read from. None: a format with no data to read, such as Codex's
// ".rules" files (Starlark) or ".cursorignore".
enum class DataFormat { None, Frontmatter, Json, Toml, Yaml };

std::string_view toString(DataFormat format);

// From the extension: "SKILL.md" and "x.mdc" -> Frontmatter, ".mcp.json" -> Json,
// "config.toml" -> Toml, "copilot-setup-steps.yml" -> Yaml, ".cursorignore" -> None.
DataFormat dataFormatOf(const std::filesystem::path& path);

struct ConfigData
{
    DataFormat format = DataFormat::None;
    bool ok = true;             // false if the text isn't valid in its format (a Markdown
                                // file always is: a frontmatter that isn't YAML is read line by line)
    nlohmann::json data;        // the frontmatter's fields (a JSON object, {} if there is none)
                                // or the whole document; null (is_null()) if not ok or format None
};

// Reads the data of the configuration file at path from its text.
ConfigData readConfigData(const std::filesystem::path& path, const std::string& text);
