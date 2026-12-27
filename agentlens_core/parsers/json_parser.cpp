#include <fstream>
#include <iostream>

#include "json_parser.h"

using nlohmann::json;

json getJson(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
        throw std::runtime_error("Cannot open " + filename);

    return json::parse(file);
}

std::vector<GitHubTreeFile> parseFilesFromJson(const json& jsonFile)
{
    std::vector<GitHubTreeFile> paths;
    for (const auto &element: jsonFile.at("tree"))
    {
        if (element.at("type") == "blob")
        {
            std::optional<std::uintmax_t> size = std::nullopt;
            std::string path;
            GitHubTreeFile file;
            try
            {
                size = element.at("size").get<int>();
                path = element.at("path").get<std::string>();

                file.path = path;
                file.optSize = size;
                file.isSymlink = element.contains("mode") && element["mode"] == "120000";
                if (element.contains("sha") && element["sha"].is_string())
                    file.blobSha = element["sha"].get<std::string>();
                paths.push_back(file);
            }
            catch(const std::exception& e)
            {
                // skip this one
                std::cerr << "Got invalid file in tree, skipping" << "\n";
                continue;
            } 
        }
    } 
    return paths;
}

// The position of the first character after the string starting at start (a '"').
static size_t endOfString(const std::string& text, size_t start)
{
    size_t i = start + 1;
    while (i < text.size())
    {
        if (text[i] == '\\')
            i += 2;   // an escaped character, maybe '"'
        else if (text[i] == '"')
            return i + 1;
        else
            ++i;
    }
    return text.size();
}

// The position of the first character after the comment starting at start ("//" or "/*").
static size_t endOfComment(const std::string& text, size_t start)
{
    if (text[start + 1] == '/')
    {
        const size_t newline = text.find('\n', start);
        return newline == std::string::npos ? text.size() : newline;
    }
    const size_t close = text.find("*/", start + 2);
    return close == std::string::npos ? text.size() : close + 2;
}

static bool isCommentStart(const std::string& text, size_t i)
{
    return text[i] == '/' && i + 1 < text.size() && (text[i + 1] == '/' || text[i + 1] == '*');
}

// The position of the next character that isn't blank or in a comment, text.size() if none.
static size_t nextSignificant(const std::string& text, size_t i)
{
    while (i < text.size())
    {
        if (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')
            ++i;
        else if (isCommentStart(text, i))
            i = endOfComment(text, i);
        else
            break;
    }
    return i;
}

// text without the commas just before a '}' or ']'. Strings and comments are kept as they are.
// "[1, 2, ]" -> "[1, 2 ]"
static std::string withoutTrailingCommas(const std::string& text)
{
    std::string result;
    size_t i = 0;
    while (i < text.size())
    {
        size_t end = i + 1;
        if (text[i] == '"')
            end = endOfString(text, i);
        else if (isCommentStart(text, i))
            end = endOfComment(text, i);
        else if (text[i] == ',')
        {
            const size_t next = nextSignificant(text, i + 1);
            if (next < text.size() && (text[next] == '}' || text[next] == ']'))
            {
                ++i;   // a trailing comma: dropped
                continue;
            }
        }
        result.append(text, i, end - i);
        i = end;
    }
    return result;
}

std::optional<json> parseJson(const std::string& text)
{
    // allow_exceptions false: an invalid text gives a "discarded" value instead of throwing.
    json parsed = json::parse(text, nullptr, false, true);
    if (parsed.is_discarded())
        parsed = json::parse(withoutTrailingCommas(text), nullptr, false, true);
    if (parsed.is_discarded())
        return std::nullopt;
    return parsed;
}
