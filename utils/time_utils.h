#pragma once
#include <optional>
#include <chrono>
#include <string>


// Converts a time string received from GitHub API to a time_point
extern std::optional<std::chrono::system_clock::time_point> fromIsoUtc(const std::string &s);
extern std::string toIsoUtc(std::chrono::system_clock::time_point tp);