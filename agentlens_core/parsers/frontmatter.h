#pragma once

#include <string>
#include <nlohmann/json.hpp>

// The frontmatter of a Markdown file: a block between a first line "---" and the next
// line "---" (or "..."), holding YAML fields.
// "---\nname: review\ndescription: Reviews a PR\n---\nSteps..."
//     -> fields {"name": "review", "description": "Reviews a PR"}, body "Steps..."
struct Frontmatter
{
    bool present = false;   // the text starts with a closed frontmatter block
    bool strictYaml = false; // the block is valid YAML; false: its fields were read line by line
    nlohmann::json fields = nlohmann::json::object();   // empty if there is none
    std::string body;       // the text after the block: the whole text if there is none
};

// Reads the frontmatter of text. A block that isn't valid YAML (Cursor writes
// "globs: *.ts", which YAML reads as an alias) is read line by line instead: top-level
// "key: value" lines, and "- item" lines under a key with no value as a list.
Frontmatter readFrontmatter(const std::string& text);
