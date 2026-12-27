#include "../analytics/permission_history.h"

#include <gtest/gtest.h>

namespace
{
    FilePermissions settings(const std::string& permissions)
    {
        const ConfigFile file(".claude/settings.json", ConfigType::Settings, 1, false, Agent::Claude, Agent::Claude);
        return readPermissions(file, "{\"permissions\":" + permissions + "}");
    }

    RepoPermissions policy(const std::string& permissions)
    {
        return combinePermissions({settings(permissions)}, Agent::Claude);
    }
}

TEST(PermissionHistory, SelectsUniqueRevisionsOfPermissionFilesOnly)
{
    ConfigFileCollection files;
    files.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 1));
    files.addConfig(ConfigFile("settings.json", ConfigType::Settings, 1));
    files.addConfig(ConfigFile("agent.md", ConfigType::Subagent, 1));
    CommitCollection history;
    history.setFileCommits("AGENTS.md", {{{"context", "2020"}}, FetchStatus::Complete});
    history.setFileCommits("settings.json", {{{"head", "2026"}, {"earlier", "2024"}}, FetchStatus::Complete});
    history.setFileCommits("agent.md", {{{"middle", "2025"}, {"earlier", "2024"}}, FetchStatus::Complete});
    const auto revisions = permissionRevisions(files, history, "head");
    ASSERT_EQ(revisions.size(), 2u);
    EXPECT_EQ(revisions[0].sha, "earlier");
    EXPECT_EQ(revisions[1].sha, "middle");
}

TEST(PermissionHistory, ComparesWinningRulesAndKeepsBothDirections)
{
    const auto before = policy(R"ex({"deny":["Bash(git *)"], "allow":["Read(./reports)"]})ex");
    const auto after = policy(R"ex({"deny":["Bash(git *)","Read(./reports)"],"allow":["Bash(git status)"]})ex");
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["direction"], "narrower");
    EXPECT_EQ(changes[0]["action"], "read");
    EXPECT_EQ(changes[0]["before"]["status"], "needs_trust");
    EXPECT_EQ(changes[0]["after"]["decision"], "deny");
    EXPECT_EQ(permissionChanges(after, before)[0]["direction"], "broader");
    const auto mixed = permissionChanges(before, policy(R"ex({"ask":["Bash(git *)"],"deny":["Read(./reports)"]})ex"));
    ASSERT_EQ(mixed.size(), 2u);
    EXPECT_NE(mixed[0]["direction"], mixed[1]["direction"]);
}

TEST(PermissionHistory, PrefixChangesAndMissingDecisions)
{
    const auto before = policy(R"ex({"allow":["Bash(git status *)"]})ex");
    const auto after = policy(R"ex({"allow":["Bash(git:*)"], "ask":["Bash(npm test)"]})ex");
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_EQ(changes[0]["subject"], "git *");
    EXPECT_TRUE(changes[0]["before"].is_null());
    EXPECT_EQ(changes[0]["direction"], "added");
    EXPECT_EQ(changes[1]["direction"], "added");
    EXPECT_TRUE(permissionChanges(after, policy(R"ex({"ask":["Bash(npm test)"],"allow":["Bash(git *)"]})ex")).empty());
}

TEST(PermissionHistory, AnAbsentRuleHasNoImpliedDecision)
{
    for (const std::string decision : {"allow", "ask", "deny"})
    {
        const auto missing = policy("{\"" + decision + "\":[\"Bash\"]}");
        const auto declared = policy("{\"" + decision + "\":[\"Bash\",\"Read\"]}");
        const auto removed = permissionChanges(declared, missing);
        ASSERT_EQ(removed.size(), 1u);
        EXPECT_EQ(removed[0]["before"]["pattern"], "Read");
        EXPECT_EQ(removed[0]["before"]["decision"], decision);
        EXPECT_TRUE(removed[0]["after"].is_null());
        EXPECT_EQ(removed[0]["direction"], "removed");
        EXPECT_EQ(removed[0]["reason"], "");
        const auto added = permissionChanges(missing, declared);
        ASSERT_EQ(added.size(), 1u);
        EXPECT_EQ(added[0]["direction"], "added");
        EXPECT_TRUE(added[0]["before"].is_null());
        EXPECT_EQ(added[0]["after"], removed[0]["before"]);
    }
}

TEST(PermissionHistory, SeparatesScopeAndDistinguishesInheritanceFromNoTools)
{
    const ConfigFile reviewer(".claude/agents/review.md", ConfigType::Subagent, 1, false, Agent::Claude);
    const ConfigFile writer(".claude/agents/write.md", ConfigType::Subagent, 1, false, Agent::Claude);
    const auto empty = readPermissions(reviewer, "---\ntools: []\n---\nReview.");
    const auto all = readPermissions(reviewer, "Review.");
    const auto other = readPermissions(writer, "Write.");
    const auto before = combinePermissions({empty, other}, Agent::Claude);
    const auto after = combinePermissions({all, other}, Agent::Claude);
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["source"], ".claude/agents/review.md");
    EXPECT_EQ(changes[0]["direction"], "broader");
    EXPECT_EQ(changes[0]["after"]["effect"], "availability");
    EXPECT_EQ(changes[0]["after"]["implicit"], true);
}

TEST(PermissionHistory, AddingAnAgentOnlyReportsEffectiveRules)
{
    auto added = policy(R"ex({"allow":["Bash"]})ex");
    EXPECT_EQ(permissionChanges({}, added)[0]["direction"], "added");
    added.rules[0].status = RuleStatus::NoEffect;
    EXPECT_TRUE(permissionChanges({}, added).empty());
}

TEST(PermissionHistory, SkillApprovalFallsBackToAnAllowanceRequiringTrust)
{
    const ConfigFile file(".claude/skills/playwright-cli/SKILL.md", ConfigType::Skill, 1, false, Agent::Claude);
    const auto skill = readPermissions(file, "---\nallowed-tools: Bash(playwright-cli *)\n---\nRun tests.");
    const auto global = settings(R"ex({"allow":["Bash(playwright-cli *)"]})ex");
    const auto before = combinePermissions({global, skill}, Agent::Claude);
    const auto after = combinePermissions({global, readPermissions(file, "Run tests.")}, Agent::Claude);
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["scope"], "skill");
    EXPECT_EQ(changes[0]["subject"], "playwright-cli *");
    EXPECT_EQ(changes[0]["before"]["status"], "active");
    EXPECT_EQ(changes[0]["after"]["status"], "needs_trust");
    EXPECT_EQ(changes[0]["direction"], "narrower");
    EXPECT_EQ(permissionChanges(after, before)[0]["direction"], "broader");
}

TEST(PermissionHistory, TrustLimitsBothGrantsAndRestrictions)
{
    auto active = policy(R"({"deny":["Bash"]})");
    auto conditional = active;
    conditional.rules[0].status = RuleStatus::NeedsTrust;
    EXPECT_EQ(permissionChanges(active, conditional)[0]["direction"], "broader");
    EXPECT_EQ(permissionChanges(conditional, active)[0]["direction"], "narrower");
    active.rules[0].decision = conditional.rules[0].decision = Decision::Allow;
    EXPECT_EQ(permissionChanges(active, conditional)[0]["direction"], "narrower");
    EXPECT_EQ(permissionChanges(conditional, active)[0]["direction"], "broader");
    active.rules[0].decision = conditional.rules[0].decision = Decision::Ask;
    EXPECT_EQ(permissionChanges(active, conditional)[0]["direction"], "changed");
    EXPECT_EQ(permissionChanges(conditional, active)[0]["direction"], "changed");
}

TEST(PermissionHistory, ReportsAddedAndRemovedScopes)
{
    const ConfigFile file(".claude/agents/test.md", ConfigType::Subagent, 1, false, Agent::Claude);
    const auto global = settings(R"ex({"allow":["Read"]})ex");
    const auto before = combinePermissions({global}, Agent::Claude);
    const auto after = combinePermissions({global, readPermissions(file, "Test.")}, Agent::Claude);
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["direction"], "added");
    EXPECT_EQ(permissionChanges(after, before)[0]["direction"], "removed");
}

TEST(PermissionHistory, ChangingAnOverrideCanRevealAnOlderGrant)
{
    const ConfigFile file(".claude/skills/test/SKILL.md", ConfigType::Skill, 1, false, Agent::Claude);
    const auto skill = readPermissions(file, "---\nallowed-tools: Bash(npm test)\n---\nTest.");
    const auto before = combinePermissions({settings(R"ex({"deny":["Bash"]})ex"), skill}, Agent::Claude);
    const auto after = combinePermissions({skill}, Agent::Claude);
    const auto changes = permissionChanges(before, after);
    ASSERT_EQ(changes.size(), 2u);
    EXPECT_EQ(changes[0]["direction"], "removed");
    EXPECT_EQ(changes[1]["direction"], "broader");
    EXPECT_EQ(changes[1]["before"]["source"], ".claude/settings.json");
    EXPECT_EQ(changes[1]["after"]["source"], ".claude/skills/test/SKILL.md");
}

TEST(PermissionHistory, InheritingInsteadOfUsingAListShowsThePreviousTools)
{
    const ConfigFile file(".claude/agents/review.md", ConfigType::Subagent, 1, false, Agent::Claude);
    const auto limited = readPermissions(file, "---\ntools: [Read, Grep]\n---\nReview.");
    const auto inherited = readPermissions(file, "Review.");
    const auto changes = permissionChanges(combinePermissions({limited}, Agent::Claude),
                                           combinePermissions({inherited}, Agent::Claude));
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["direction"], "broader");
    EXPECT_EQ(changes[0]["before"]["pattern"], "Read, Grep");
    EXPECT_EQ(changes[0]["before"]["decision"], "listed");
}

TEST(PermissionHistory, AToolStillExcludedByAFiniteListIsNotNewlyAllowed)
{
    const ConfigFile file(".claude/agents/review.md", ConfigType::Subagent, 1, false, Agent::Claude);
    const auto exceptShell = readPermissions(file, "---\ndisallowedTools: [Bash]\n---\nReview.");
    const auto readOnly = readPermissions(file, "---\ntools: [Read]\n---\nReview.");
    const auto changes = permissionChanges(combinePermissions({exceptShell}, Agent::Claude),
                                           combinePermissions({readOnly}, Agent::Claude));
    ASSERT_EQ(changes.size(), 1u);
    EXPECT_EQ(changes[0]["direction"], "narrower");
    EXPECT_EQ(changes[0]["after"]["pattern"], "Read");
}
