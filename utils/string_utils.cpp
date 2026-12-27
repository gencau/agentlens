#include "string_utils.h"

#include <cctype>

bool startsWith(std::string_view text, std::string_view start)
{
    return text.compare(0, start.size(), start) == 0;
}

bool endsWith(std::string_view text, std::string_view end)
{
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

bool contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

std::string lowercase(std::string text)
{
    for (char& c : text)
        // Cast to unsigned char: a UTF-8 byte is negative as a char, which tolower doesn't accept.
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trim(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return "";
    const size_t last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

std::string strip(const std::string& text, const std::string& front, const std::string& back)
{
    size_t first = 0;
    size_t last = text.size();
    while (first < last && front.find(text[first]) != std::string::npos)
        ++first;
    while (last > first && back.find(text[last - 1]) != std::string::npos)
        --last;
    return text.substr(first, last - first);
}

std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::string line;
    for (char c : text)
    {
        if (c == '\n')
        {
            lines.push_back(line);
            line.clear();
        }
        else if (c != '\r')
            line += c;
    }
    lines.push_back(line);
    return lines;
}
