#include <iostream>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <mutex>

#include "logging.h"

// Writes a line to stderr; the mutex keeps lines from different threads from interleaving.
void logLine(const std::string& message)
{
    // log a message with the timestamp
    static std::mutex m;
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
    localtime_r(&now, &tm);
    std::lock_guard<std::mutex> lock(m);
    std::cerr << std::put_time(&tm, "%F %T") << "  " << message << '\n';
}

