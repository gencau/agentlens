#pragma once

#include <ctime>
#include <mutex>
#include <string>

// Reserve for other analyses, in GitHub REST requests.
constexpr int REST_RESERVE = 500;

struct GitHubPause
{
    std::string message;
    std::time_t retryAt = 0;
};

// One shared GitHub account. Times are Unix seconds.
class GitHubRateLimit
{
public:
    GitHubPause tryStartRequest(bool graphql, bool background, std::time_t now);
    void observe(bool graphql, int status, const std::string& remaining, const std::string& reset,
                 const std::string& retryAfter, const std::string& limit, bool secondary, std::time_t now);
    GitHubPause backgroundPause(std::time_t now);
    int remaining(std::time_t now);

private:
    void expire(std::time_t now);
    GitHubPause pause(bool graphql, bool background, std::time_t now) const;

    std::mutex m_mutex;
    int m_remaining = -1;
    int m_limit = -1;
    std::time_t m_reset = 0;
    std::time_t m_retry = 0;
    std::time_t m_graphqlReset = 0;
};
