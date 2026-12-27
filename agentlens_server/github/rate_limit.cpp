#include "rate_limit.h"

#include <algorithm>
#include <charconv>
#include <limits>

// Read a nonnegative integer header. Missing or malformed values return -1.
static long long headerNumber(const std::string& text)
{
    long long n = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, n);
    if (result.ec != std::errc() || result.ptr != end || n < 0)
        return -1;
    return n;
}

void GitHubRateLimit::expire(std::time_t now)
{
    if (m_reset && now >= m_reset)
    {
        m_remaining = -1;
        m_reset = 0;
    }
}

GitHubPause GitHubRateLimit::pause(bool graphql, bool background, std::time_t now) const
{
    if (graphql && m_graphqlReset > now)
        return {"GitHub's GraphQL quota is exhausted.", std::max(m_graphqlReset, m_retry)};
    if (!graphql && m_remaining == 0)
        return {"GitHub's REST quota is exhausted.", std::max(m_reset, m_retry)};
    if (background && m_remaining >= 0 && m_remaining <= REST_RESERVE)
    {
        if (m_limit > 0 && m_limit <= REST_RESERVE)
            return {"The GitHub REST quota is too small for background analysis. Use a token with a higher quota.", 0};
        return {"Keeping the last " + std::to_string(REST_RESERVE) + " GitHub REST requests for other analyses.",
                std::max(m_reset, m_retry)};
    }
    if (m_retry > now)
        return {"GitHub asked us to pause requests.", m_retry};
    return {};
}

GitHubPause GitHubRateLimit::tryStartRequest(bool graphql, bool background, std::time_t now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    expire(now);
    const GitHubPause blocked = pause(graphql, background, now);
    if (blocked.message.empty() && !graphql && m_remaining > 0)
        --m_remaining;
    return blocked;
}

GitHubPause GitHubRateLimit::backgroundPause(std::time_t now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    expire(now);
    return pause(false, true, now);
}

int GitHubRateLimit::remaining(std::time_t now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    expire(now);
    return m_remaining;
}

void GitHubRateLimit::observe(bool graphql, int status, const std::string& remaining, const std::string& reset,
                              const std::string& retryAfter, const std::string& limit, bool secondary, std::time_t now)
{
    const long long left = headerNumber(remaining);
    const long long maximum = headerNumber(limit);
    const long long until = headerNumber(reset);
    const long long delay = headerNumber(retryAfter);
    std::lock_guard<std::mutex> lock(m_mutex);
    expire(now);

    if (delay > 0 && delay <= std::numeric_limits<std::time_t>::max() - now)
        m_retry = std::max(m_retry, now + static_cast<std::time_t>(delay));
    else if ((status == 429 || secondary) && left != 0)
        m_retry = std::max(m_retry, now + 60);

    if (until >= 0 && until <= now)
        return;
    if (graphql)
    {
        if (left == 0)
            m_graphqlReset = until > now ? until : now + 60;
        return;
    }

    if (left < 0 || left > std::numeric_limits<int>::max())
        return;
    if (maximum > 0 && maximum <= std::numeric_limits<int>::max())
        m_limit = static_cast<int>(maximum);
    if (m_remaining < 0 || left < m_remaining)
        m_remaining = static_cast<int>(left);
    if (until > now)
        m_reset = std::max(m_reset, static_cast<std::time_t>(until));
    else if (!m_reset) // fallback in case no retry time is specified in the header
        m_reset = now + 60;
}
