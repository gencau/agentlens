#include "frontmatter.h"
#include "yaml_parser.h"
#include "../../utils/string_utils.h"

#include <vector>

using nlohmann::json;

// Used only when the frontmatter isn't valid YAML (see lenientFields): one value from a
// line read on its own, after "key:" or "- ". Quoted, the text inside the quotes; otherwise
// typed as YAML types a plain value, except that a "*" is never read as an alias.
// "'src/**'" -> "src/**", "true" -> true, "42" -> 42, "*.css, **/*.scss" -> "*.css, **/*.scss"
static json lenientValue(const std::string& written)
{
    const std::string value = trim(written);
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
        return value.substr(1, value.size() - 2);
    return yamlScalar(value);
}

// Called by readFrontmatter when the YAML parser rejects the block (Cursor's unquoted
// "globs: *.ts" starts a YAML alias): the block is then read line by line instead.
// Keeps top-level "key: value" lines, and the "- item" lines under a key with no value as
// a list; indented lines, nested maps and comments are skipped.
// {"globs: *.ts", "paths:", "  - src/**"} -> {"globs": "*.ts", "paths": ["src/**"]}
static json lenientFields(const std::vector<std::string>& lines)
{
    json fields = json::object();
    std::string listKey;   // the key whose "- item" lines are being read, "" if none
    for (const std::string& line : lines)
    {
        const std::string trimmed = trim(line);
        if (trimmed.empty() || trimmed[0] == '#')
            continue;
        if (!listKey.empty() && (line[0] == ' ' || line[0] == '-') && startsWith(trimmed, "- "))
        {
            fields[listKey].push_back(lenientValue(trimmed.substr(2)));
            continue;
        }
        listKey.clear();

        const size_t colon = line.find(':');
        if (line[0] == ' ' || line[0] == '\t' || colon == std::string::npos)
            continue;   // not a top-level key
        const std::string key = trim(line.substr(0, colon));
        const std::string value = trim(line.substr(colon + 1));
        if (value.empty())
        {
            listKey = key;
            fields[key] = json::array();
        }
        else
            fields[key] = lenientValue(value);
    }
    // A key with no value and no items is null, as in YAML.
    for (auto& field : fields.items())
    {
        if (field.value().is_array() && field.value().empty())
            field.value() = nullptr;
    }
    return fields;
}

Frontmatter readFrontmatter(const std::string& text)
{
    Frontmatter result;
    result.body = text;

    // A byte order mark before the first "---" is not part of the text.
    const std::string bom = "\xEF\xBB\xBF";
    const std::string start = text.compare(0, bom.size(), bom) == 0 ? text.substr(bom.size()) : text;
    const std::vector<std::string> lines = splitLines(start);
    if (lines.empty() || trim(lines[0]) != "---")
        return result;

    size_t end = 1;
    while (end < lines.size() && trim(lines[end]) != "---" && trim(lines[end]) != "...")
        ++end;
    if (end == lines.size())
        return result;   // never closed: not a frontmatter

    std::vector<std::string> block;
    std::string yaml;
    for (size_t i = 1; i < end; ++i)
    {
        block.push_back(lines[i]);
        yaml += lines[i] + "\n";
    }

    result.present = true;
    std::string body;
    for (size_t i = end + 1; i < lines.size(); ++i)
        body += lines[i] + (i + 1 < lines.size() ? "\n" : "");
    result.body = body;

    const std::optional<json> parsed = parseYaml(yaml);
    if (parsed && (parsed->is_object() || parsed->is_null()))
    {
        result.strictYaml = true;
        if (parsed->is_object())
            result.fields = *parsed;
        return result;
    }
    // Not valid YAML: read the block line by line instead.
    result.fields = lenientFields(block);
    return result;
}
