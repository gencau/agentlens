#include "starlark_parser.h"
#include "../../utils/string_utils.h"

#include <cctype>

using nlohmann::json;

// Lists inside lists deeper than this make the statement unread.
static const int MAX_DEPTH = 64;

namespace
{
// The text being read and the position in it.
struct Reader
{
    const std::string& text;
    size_t pos;
};
}

static bool atEnd(const Reader& reader)
{
    return reader.pos >= reader.text.size();
}

static char current(const Reader& reader)
{
    return atEnd(reader) ? '\0' : reader.text[reader.pos];
}

// Skips spaces and comments, and line breaks too if newlines is true (inside brackets).
static void skipSpace(Reader& reader, bool newlines)
{
    while (!atEnd(reader))
    {
        const char c = current(reader);
        if (c == ' ' || c == '\t' || c == '\r' || (newlines && c == '\n'))
            ++reader.pos;
        else if (c == '\\' && reader.pos + 1 < reader.text.size() && reader.text[reader.pos + 1] == '\n')
            reader.pos += 2;    // a line continued on the next
        else if (c == '#')
        {
            while (!atEnd(reader) && current(reader) != '\n')
                ++reader.pos;
        }
        else
            break;
    }
}

static bool isNameStart(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

static bool isNamePart(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// A name: prefix_rule, decision, True.
static bool readName(Reader& reader, std::string& name)
{
    if (!isNameStart(current(reader)))
        return false;
    const size_t start = reader.pos;
    while (isNamePart(current(reader)))
        ++reader.pos;
    name = reader.text.substr(start, reader.pos - start);
    return true;
}

// What an escape after a backslash stands for: 'n' -> "\n", '"' -> "\"". An unknown
// escape keeps its backslash, as in a regular expression: 'd' -> "\\d".
static std::string escaped(char c)
{
    switch (c)
    {
        case 'n':  return "\n";
        case 't':  return "\t";
        case 'r':  return "\r";
        case '\\': return "\\";
        case '"':  return "\"";
        case '\'': return "'";
        default:   return std::string("\\") + c;
    }
}

// True if a string literal starts at the reader's position: a quote, or r and a quote.
static bool atString(const Reader& reader)
{
    const char c = current(reader);
    if (c == '"' || c == '\'')
        return true;
    if ((c == 'r' || c == 'R') && reader.pos + 1 < reader.text.size())
        return reader.text[reader.pos + 1] == '"' || reader.text[reader.pos + 1] == '\'';
    return false;
}

// A string literal, where atString is true: "x", 'x', """x""", '''x''', and raw
// strings r"x" (no escapes). False if it doesn't end.
static bool readString(Reader& reader, std::string& value)
{
    const bool raw = current(reader) == 'r' || current(reader) == 'R';
    if (raw)
        ++reader.pos;
    const char quote = current(reader);
    const std::string triple(3, quote);
    const bool isTriple = reader.text.compare(reader.pos, 3, triple) == 0;
    reader.pos += isTriple ? 3 : 1;

    value.clear();
    while (!atEnd(reader))
    {
        const char c = current(reader);
        if (isTriple && reader.text.compare(reader.pos, 3, triple) == 0)
        {
            reader.pos += 3;
            return true;
        }
        if (!isTriple && c == quote)
        {
            ++reader.pos;
            return true;
        }
        if (!isTriple && c == '\n')
            return false;
        if (c == '\\' && !raw && reader.pos + 1 < reader.text.size())
        {
            value += escaped(reader.text[reader.pos + 1]);
            reader.pos += 2;
            continue;
        }
        value += c;
        ++reader.pos;
    }
    return false;
}

static bool readValue(Reader& reader, json& value, int depth);

// The items of a list or tuple, after its opening bracket, up to close.
static bool readItems(Reader& reader, char close, json& items, int depth)
{
    items = json::array();
    while (true)
    {
        skipSpace(reader, true);
        if (current(reader) == close)
        {
            ++reader.pos;
            return true;
        }
        json item;
        if (!readValue(reader, item, depth + 1))
            return false;
        items.push_back(item);
        skipSpace(reader, true);
        if (current(reader) == ',')
            ++reader.pos;
        else if (current(reader) != close)
            return false;
    }
}

// A literal: a string, an integer, True, False, None, a list or a tuple.
static bool readValue(Reader& reader, json& value, int depth)
{
    if (depth > MAX_DEPTH)
        return false;
    skipSpace(reader, true);
    const char c = current(reader);
    if (c == '[' || c == '(')
    {
        ++reader.pos;
        return readItems(reader, c == '[' ? ']' : ')', value, depth);
    }
    if (atString(reader))
    {
        std::string text;
        if (!readString(reader, text))
            return false;
        value = text;
        return true;
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c)))
    {
        const size_t start = reader.pos;
        ++reader.pos;
        while (std::isdigit(static_cast<unsigned char>(current(reader))))
            ++reader.pos;
        const std::string digits = reader.text.substr(start, reader.pos - start);
        if (digits == "-" || digits.size() > 18 || isNamePart(current(reader)) || current(reader) == '.')
            return false;
        value = std::stoll(digits);
        return true;
    }
    std::string name;
    if (!readName(reader, name))
        return false;
    if (name == "True")
        value = true;
    else if (name == "False")
        value = false;
    else if (name == "None")
        value = nullptr;
    else
        return false;   // a variable: not a literal
    return true;
}

// The arguments of a call, after its "(": values, or name = value.
static bool readArguments(Reader& reader, StarlarkCall& call)
{
    while (true)
    {
        skipSpace(reader, true);
        if (current(reader) == ')')
        {
            ++reader.pos;
            return true;
        }
        const size_t start = reader.pos;
        std::string name;
        bool keyword = false;
        if (readName(reader, name))
        {
            skipSpace(reader, true);
            keyword = current(reader) == '=' && (reader.pos + 1 >= reader.text.size() || reader.text[reader.pos + 1] != '=');
        }
        json value;
        if (keyword)
        {
            ++reader.pos;
            if (!readValue(reader, value, 0))
                return false;
            call.keywords[name] = value;
        }
        else
        {
            reader.pos = start;
            if (!readValue(reader, value, 0))
                return false;
            call.positional.push_back(value);
        }
        skipSpace(reader, true);
        if (current(reader) == ',')
            ++reader.pos;
        else if (current(reader) != ')')
            return false;
    }
}

// A statement that is one call with literal arguments, ending the line.
static bool readCall(Reader& reader, StarlarkCall& call)
{
    if (!readName(reader, call.function))
        return false;
    skipSpace(reader, false);
    if (current(reader) != '(')
        return false;
    ++reader.pos;
    if (!readArguments(reader, call))
        return false;
    skipSpace(reader, false);
    if (current(reader) == ';')
        ++reader.pos;
    skipSpace(reader, false);
    return atEnd(reader) || current(reader) == '\n';
}

// Moves past the statement at the reader's position: to the end of its line, or further
// while brackets are open.
static void skipStatement(Reader& reader)
{
    int depth = 0;
    while (!atEnd(reader))
    {
        const char c = current(reader);
        std::string ignored;
        if (c == '#')
        {
            while (!atEnd(reader) && current(reader) != '\n')
                ++reader.pos;
        }
        else if (atString(reader))
        {
            const size_t before = reader.pos;
            if (!readString(reader, ignored))
                reader.pos = before + 1;
        }
        else if (c == '\n' && depth == 0)
        {
            ++reader.pos;
            return;
        }
        else
        {
            if (c == '(' || c == '[' || c == '{')
                ++depth;
            else if ((c == ')' || c == ']' || c == '}') && depth > 0)
                --depth;
            ++reader.pos;
        }
    }
}

StarlarkFile readStarlarkCalls(const std::string& text)
{
    StarlarkFile file;
    Reader reader{text, 0};
    // The line of position counted, kept as the reader moves forward.
    int line = 1;
    size_t counted = 0;
    while (true)
    {
        skipSpace(reader, true);
        if (atEnd(reader))
            break;
        const size_t start = reader.pos;
        for (; counted < start; ++counted)
        {
            if (text[counted] == '\n')
                ++line;
        }
        StarlarkCall call;
        call.line = line;
        // An indented statement is inside a loop, a condition or a function: not read.
        const bool indented = start > 0 && text[start - 1] != '\n';
        if (!indented && readCall(reader, call))
        {
            file.calls.push_back(call);
            continue;
        }
        reader.pos = start;
        skipStatement(reader);
        const size_t lineEnd = text.find('\n', start);
        StarlarkStatement statement;
        statement.line = call.line;
        statement.text = trim(text.substr(start, lineEnd == std::string::npos ? std::string::npos : lineEnd - start));
        file.unread.push_back(statement);
    }
    return file;
}
