#include "yaml_parser.h"

#include <regex>
#include <stdexcept>
#include <yaml-cpp/yaml.h>

using nlohmann::json;

namespace
{
    // Those limits prevent a DoS attack
    // Deeper nesting than this makes the document invalid.
    constexpr int MAX_DEPTH = 64;
    // The most values one document may turn into. An alias (*name) repeats what its anchor
    // holds, so a few lines can expand to billions of values.
    constexpr int MAX_VALUES = 100000;
    // Longer values are never read as numbers. std::regex is recursive, so matching a
    // value of hundreds of thousands of digits could use up the stack.
    constexpr size_t MAX_NUMBER_LENGTH = 64;

    // Counts the values converted so far, to stop at MAX_VALUES.
    struct Conversion
    {
        int values = 0;
        bool tooBig = false;
    };
}

// An integer from text written in base ("0x1F" without its "0x", base 16), or the text
// itself if it doesn't fit in 64 bits.
static json integer(const std::string& digits, const std::string& text, int base)
{
    try
    {
        return std::stoll(digits, nullptr, base);
    }
    catch (const std::out_of_range&)
    {
        return text;
    }
}

json yamlScalar(const std::string& text)
{
    if (text.empty() || text == "~" || text == "null" || text == "Null" || text == "NULL")
        return nullptr;
    if (text == "true" || text == "True" || text == "TRUE")
        return true;
    if (text == "false" || text == "False" || text == "FALSE")
        return false;
    if (text.size() > MAX_NUMBER_LENGTH)
        return text;

    static const std::regex decimal("[-+]?[0-9]+");
    static const std::regex octal("0o[0-7]+");
    static const std::regex hexadecimal("0x[0-9a-fA-F]+");
    static const std::regex floating("[-+]?(\\.[0-9]+|[0-9]+(\\.[0-9]*)?)([eE][-+]?[0-9]+)?");
    if (std::regex_match(text, decimal))
        return integer(text, text, 10);
    if (std::regex_match(text, octal))
        return integer(text.substr(2), text, 8);
    if (std::regex_match(text, hexadecimal))
        return integer(text.substr(2), text, 16);
    if (std::regex_match(text, floating))
    {
        try
        {
            return std::stod(text);
        }
        catch (const std::out_of_range&)
        {
            return text;
        }
    }
    return text;
}

// A map key as text: a scalar as written, anything else as YAML.
static std::string keyText(const YAML::Node& key)
{
    return key.IsScalar() ? key.Scalar() : YAML::Dump(key);
}

static json toJson(const YAML::Node& node, int depth, Conversion& conversion)
{
    ++conversion.values;
    if (conversion.values > MAX_VALUES || depth > MAX_DEPTH)
    {
        conversion.tooBig = true;
        return nullptr;
    }

    switch (node.Type())
    {
        case YAML::NodeType::Sequence:
        {
            json items = json::array();
            for (const YAML::Node& item : node)
            {
                items.push_back(toJson(item, depth + 1, conversion));
                if (conversion.tooBig)
                    break;
            }
            return items;
        }
        case YAML::NodeType::Map:
        {
            json fields = json::object();
            for (YAML::const_iterator it = node.begin(); it != node.end(); ++it)
            {
                fields[keyText(it->first)] = toJson(it->second, depth + 1, conversion);
                if (conversion.tooBig)
                    break;
            }
            return fields;
        }
        case YAML::NodeType::Scalar:
            // "?" is the tag of a plain scalar; quoted and block scalars get "!".
            if (node.Tag() == "?")
                return yamlScalar(node.Scalar());
            return node.Scalar();
        default:   // Null, Undefined
            return nullptr;
    }
}

std::optional<json> parseYaml(const std::string& text)
{
    YAML::Node root;
    try
    {
        root = YAML::Load(text);
    }
    catch (const YAML::Exception&)
    {
        return std::nullopt;
    }

    Conversion conversion;
    json result = toJson(root, 0, conversion);
    if (conversion.tooBig)
        return std::nullopt;
    return result;
}
