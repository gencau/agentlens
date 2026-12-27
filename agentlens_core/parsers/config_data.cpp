#include "config_data.h"
#include "frontmatter.h"
#include "json_parser.h"
#include "toml_parser.h"
#include "yaml_parser.h"

#include <optional>

using nlohmann::json;

std::string_view toString(DataFormat format)
{
    switch (format)
    {
        case DataFormat::None:        return "None";
        case DataFormat::Frontmatter: return "Frontmatter";
        case DataFormat::Json:        return "Json";
        case DataFormat::Toml:        return "Toml";
        case DataFormat::Yaml:        return "Yaml";
    }
    return "None";
}

DataFormat dataFormatOf(const std::filesystem::path& path)
{
    const std::string extension = path.extension().string();
    if (extension == ".md" || extension == ".mdc")
        return DataFormat::Frontmatter;
    if (extension == ".json")
        return DataFormat::Json;
    if (extension == ".toml")
        return DataFormat::Toml;
    if (extension == ".yml" || extension == ".yaml")
        return DataFormat::Yaml;
    return DataFormat::None;
}

ConfigData readConfigData(const std::filesystem::path& path, const std::string& text)
{
    ConfigData result;
    result.format = dataFormatOf(path);

    std::optional<json> parsed;
    switch (result.format)
    {
        case DataFormat::None:
            return result;
        case DataFormat::Frontmatter:
            result.data = readFrontmatter(text).fields;
            return result;
        case DataFormat::Json:
            parsed = parseJson(text);
            break;
        case DataFormat::Toml:
            parsed = parseToml(text);
            break;
        case DataFormat::Yaml:
            parsed = parseYaml(text);
            break;
    }
    if (parsed)
        result.data = *parsed;
    else
        result.ok = false;
    return result;
}
