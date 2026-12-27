#include "../github/rate_limit.h"

#include <gtest/gtest.h>

TEST(GitHubRateLimitTest, ReservesRequestsBeforeParallelRepliesArrive)
{
    GitHubRateLimit limits;
    limits.observe(false, 200, "502", "1200", "", "5000", false, 100);
    EXPECT_TRUE(limits.tryStartRequest(false, true, 101).message.empty());
    EXPECT_TRUE(limits.tryStartRequest(false, true, 101).message.empty());
    EXPECT_EQ(limits.tryStartRequest(false, true, 101).retryAt, 1200);
    limits.observe(false, 200, "501", "1200", "", "5000", false, 102);
    EXPECT_EQ(limits.remaining(102), REST_RESERVE);
    EXPECT_TRUE(limits.tryStartRequest(false, false, 103).message.empty());
    EXPECT_EQ(limits.remaining(103), REST_RESERVE - 1);
    EXPECT_TRUE(limits.backgroundPause(1200).message.empty());
    EXPECT_EQ(limits.remaining(1200), -1);
}

TEST(GitHubRateLimitTest, IndependentRestAndGraphqlWindows)
{
    GitHubRateLimit limits;
    limits.observe(false, 200, "900", "500", "", "5000", false, 100);
    limits.observe(true, 200, "0", "400", "", "5000", false, 101);
    EXPECT_EQ(limits.tryStartRequest(true, false, 102).retryAt, 400);
    EXPECT_TRUE(limits.tryStartRequest(false, true, 103).message.empty());
    EXPECT_EQ(limits.remaining(103), 899);
    limits.observe(false, 403, "0", "500", "", "5000", false, 104);
    EXPECT_EQ(limits.tryStartRequest(false, false, 401).retryAt, 500);
    EXPECT_TRUE(limits.tryStartRequest(true, false, 401).message.empty());
    EXPECT_TRUE(limits.tryStartRequest(false, true, 500).message.empty());
}

TEST(GitHubRateLimitTest, CooldownCoversAllWorkersAndRespectsPrimaryReset)
{
    GitHubRateLimit limits;
    limits.observe(false, 429, "850", "500", "90", "5000", false, 100);
    EXPECT_EQ(limits.tryStartRequest(false, true, 101).retryAt, 190);
    EXPECT_EQ(limits.tryStartRequest(true, false, 102).retryAt, 190);
    EXPECT_TRUE(limits.tryStartRequest(false, true, 190).message.empty());
    limits.observe(false, 403, "0", "500", "20", "5000", false, 200);
    EXPECT_EQ(limits.backgroundPause(201).retryAt, 500);
    EXPECT_EQ(limits.tryStartRequest(false, false, 221).retryAt, 500);
}

TEST(GitHubRateLimitTest, SecondaryLimitWithoutHeadersAndUnrelatedForbidden)
{
    GitHubRateLimit limits;
    limits.observe(false, 403, "", "", "", "", false, 100);
    EXPECT_TRUE(limits.tryStartRequest(false, true, 100).message.empty());
    limits.observe(false, 403, "bad", "", "malformed", "", true, 100);
    EXPECT_EQ(limits.tryStartRequest(false, false, 110).retryAt, 160);
    EXPECT_TRUE(limits.tryStartRequest(false, true, 160).message.empty());
    limits.observe(false, 429, "", "", "", "", false, 200);
    EXPECT_EQ(limits.backgroundPause(201).retryAt, 260);
}

TEST(GitHubRateLimitTest, SmallQuotaLeavesForegroundAvailable)
{
    GitHubRateLimit limits;
    limits.observe(false, 200, "58", "500", "", "60", false, 100);
    EXPECT_FALSE(limits.tryStartRequest(false, true, 101).message.empty());
    EXPECT_TRUE(limits.tryStartRequest(false, false, 102).message.empty());
    EXPECT_TRUE(limits.tryStartRequest(true, false, 102).message.empty());
}
