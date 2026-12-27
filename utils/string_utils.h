#pragma once

#include <string>
#include <string_view>
#include <vector>

// Small text helpers shared by the core and the server.

// startsWith("src/main.ts", "src/") -> true
bool startsWith(std::string_view text, std::string_view start);

// endsWith("renovate[bot]", "[bot]") -> true
bool endsWith(std::string_view text, std::string_view end);

// contains("your-api-key", "your-") -> true
bool contains(std::string_view text, std::string_view part);

// ASCII letters in lower case; other bytes, such as UTF-8 ones, are kept.
// lowercase("README.MD") -> "readme.md"
std::string lowercase(std::string text);

// Without spaces, tabs and "\r" at both ends.
// trim("  globs: *.ts \r") -> "globs: *.ts"
std::string trim(const std::string& text);

// Without any of the characters of front at the start and of back at the end.
// strip("'src/**'", "'", "'") -> "src/**", strip("(see main.ts).", "(", ").") -> "see main.ts"
std::string strip(const std::string& text, const std::string& front, const std::string& back);

// The lines of text, without "\n" and "\r". A text ending in "\n" ends with an empty line.
// splitLines("a\r\nb\n") -> {"a", "b", ""}
std::vector<std::string> splitLines(const std::string& text);
