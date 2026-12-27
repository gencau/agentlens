#include "toml_parser.h"

#include <cmath>
#include <sstream>
#include <toml++/toml.hpp>

using nlohmann::json;

// A date, time or date-time as toml++ writes it: "1979-05-27", "07:32:00",
// "1979-05-27T07:32:00Z".
static std::string asText(const toml::date& value)
{
    std::ostringstream text;
    text << value;
    return text.str();
}

static std::string asText(const toml::time& value)
{
    std::ostringstream text;
    text << value;
    return text.str();
}

static std::string asText(const toml::date_time& value)
{
    std::ostringstream text;
    text << value;
    return text.str();
}

static json toJson(const toml::node& node)
{
    if (const toml::table* table = node.as_table())
    {
        json fields = json::object();
        for (const auto& [key, value] : *table)
            fields[std::string(key.str())] = toJson(value);
        return fields;
    }
    if (const toml::array* array = node.as_array())
    {
        json items = json::array();
        for (const toml::node& item : *array)
            items.push_back(toJson(item));
        return items;
    }
    if (const toml::value<std::string>* text = node.as_string())
        return text->get();
    if (const toml::value<int64_t>* number = node.as_integer())
        return number->get();
    if (const toml::value<double>* number = node.as_floating_point())
    {
        const double value = number->get();
        if (std::isnan(value))
            return "nan";
        if (std::isinf(value))
            return value > 0 ? "inf" : "-inf";
        return value;
    }
    if (const toml::value<bool>* flag = node.as_boolean())
        return flag->get();
    if (const toml::value<toml::date>* date = node.as_date())
        return asText(date->get());
    if (const toml::value<toml::time>* time = node.as_time())
        return asText(time->get());
    if (const toml::value<toml::date_time>* dateTime = node.as_date_time())
        return asText(dateTime->get());
    return nullptr;
}

std::optional<json> parseToml(const std::string& text)
{
    try
    {
        const toml::table root = toml::parse(text);
        return toJson(root);
    }
    catch (const toml::parse_error&)
    {
        return std::nullopt;
    }
}
