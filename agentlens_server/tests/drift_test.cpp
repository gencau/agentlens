#include "../analytics/drift.h"

#include <gtest/gtest.h>
#include <initializer_list>
#include <utility>

namespace
{
// A file's history from (sha, date) pairs, newest first like GitHub's.
FileCommits history(std::initializer_list<std::pair<const char*, const char*>> commits, bool complete = true)
{
    FileCommits file;
    for (const auto& [sha, date] : commits)
        file.commits.push_back(GitHubCommit{sha, date});
    file.status = complete ? FetchStatus::Complete : FetchStatus::Truncated;
    return file;
}

// A context file big enough to be a copy, not a pointer.
ConfigFile copy(const char* path)
{
    return ConfigFile(path, ConfigType::Context, 2000);
}

const char* const MAY_1 = "2026-05-01T10:00:00Z";
const char* const MAY_2 = "2026-05-02T10:00:00Z";
const char* const MAY_3 = "2026-05-03T10:00:00Z";
const char* const MAY_4 = "2026-05-04T10:00:00Z";
const char* const MAY_5 = "2026-05-05T10:00:00Z";
} // namespace

TEST(DuplicateDriftTest, CopiesChangedTogetherAreUpdatedTogether)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy("CLAUDE.md"));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", MAY_2}, {"c1", MAY_1}}));
    commits.setFileCommits("CLAUDE.md", history({{"c2", MAY_2}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].folder, "");
    EXPECT_EQ(groups[0].status, DuplicateStatus::UpdatedTogether);
    EXPECT_EQ(groups[0].behind, 0);
    EXPECT_EQ(groups[0].files[0].lastChange, MAY_2);
}

TEST(DuplicateDriftTest, CountsEachMissedCommitOnce)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy("CLAUDE.md"));
    configs.addConfig(copy("GEMINI.md"));
    CommitCollection commits;
    // CLAUDE.md last changed in c2. Since then: c5 and c3 (AGENTS.md) and c4 (both
    // AGENTS.md and GEMINI.md, counted once): 3 commits.
    commits.setFileCommits("AGENTS.md", history({{"c5", MAY_5}, {"c4", MAY_4}, {"c3", MAY_3}, {"c1", MAY_1}}));
    commits.setFileCommits("GEMINI.md", history({{"c4", MAY_4}, {"c2", MAY_2}}));
    commits.setFileCommits("CLAUDE.md", history({{"c2", MAY_2}, {"c1", MAY_1}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].status, DuplicateStatus::Stale);
    EXPECT_EQ(groups[0].behind, 3);

    // Files are sorted by path: AGENTS.md, CLAUDE.md, GEMINI.md.
    EXPECT_EQ(groups[0].files[0].behind, 0);
    EXPECT_EQ(groups[0].files[1].behind, 3);   // CLAUDE.md
    EXPECT_EQ(groups[0].files[2].behind, 1);   // GEMINI.md missed c5
}

TEST(DuplicateDriftTest, OneOrTwoMissedChangesIsDrifting)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy("CLAUDE.md"));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c3", MAY_3}, {"c1", MAY_1}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAY_1}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].status, DuplicateStatus::Drifting);
    EXPECT_EQ(groups[0].behind, 1);
}

TEST(DuplicateDriftTest, SymlinksAndPointersCannotDrift)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 9, true));   // -> AGENTS.md
    configs.addConfig(ConfigFile("GEMINI.md", ConfigType::Context, 12));        // "@AGENTS.md"
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c3", MAY_3}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAY_1}}));
    commits.setFileCommits("GEMINI.md", history({{"c1", MAY_1}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].status, DuplicateStatus::Linked);
    EXPECT_EQ(groups[0].files[1].role, DuplicateRole::Symlink);
    EXPECT_EQ(groups[0].files[2].role, DuplicateRole::Pointer);
    EXPECT_EQ(groups[0].behind, 0);
}

TEST(DuplicateDriftTest, OnlyRealCopiesAreCompared)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy("CLAUDE.md"));
    configs.addConfig(ConfigFile("GEMINI.md", ConfigType::Context, 9, true));   // a link, never changes
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", MAY_2}}));
    commits.setFileCommits("CLAUDE.md", history({{"c2", MAY_2}}));
    commits.setFileCommits("GEMINI.md", history({{"c1", MAY_1}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].status, DuplicateStatus::UpdatedTogether);
    EXPECT_EQ(groups[0].files[2].behind, 0);
}

TEST(DuplicateDriftTest, GroupsByTheFolderTheFilesApplyTo)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy(".github/copilot-instructions.md"));          // applies to the root
    configs.addConfig(copy("packages/web/AGENTS.md"));
    configs.addConfig(copy("packages/web/.claude/CLAUDE.md"));           // applies to packages/web
    configs.addConfig(copy("packages/api/CLAUDE.md"));                   // alone: no group
    configs.addConfig(copy("CLAUDE.local.md"));                          // personal: not a duplicate
    configs.addConfig(ConfigFile("ext/GEMINI.md", ConfigType::Plugin, 2000));   // a plugin's
    configs.addConfig(copy("ext/AGENTS.md"));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, CommitCollection{});
    ASSERT_EQ(groups.size(), 2);
    EXPECT_EQ(groups[0].folder, "");
    ASSERT_EQ(groups[0].files.size(), 2);
    EXPECT_EQ(groups[0].files[0].path, ".github/copilot-instructions.md");
    EXPECT_EQ(groups[0].files[1].path, "AGENTS.md");
    EXPECT_EQ(groups[1].folder, "packages/web");
    EXPECT_EQ(groups[1].files.size(), 2);
}

TEST(DuplicateDriftTest, MissingOrCutOffHistoryIsIncomplete)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(copy("CLAUDE.md"));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c2", MAY_2}}, /*complete=*/false));
    commits.setFileCommits("CLAUDE.md", history({{"c2", MAY_2}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_FALSE(groups[0].complete);

    // Without any history, the group can't be compared.
    groups = findDuplicateGroups(configs, CommitCollection{});
    EXPECT_FALSE(groups[0].complete);
    EXPECT_EQ(groups[0].status, DuplicateStatus::Linked);
}

TEST(DuplicateDriftTest, SameContentIsIdenticalWhateverTheHistory)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 2000, false, 0, 0, "blob1"));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 2000, false, 0, 0, "blob1"));
    CommitCollection commits;
    // CLAUDE.md missed three changes, but its content ended up the same.
    commits.setFileCommits("AGENTS.md", history({{"c4", MAY_4}, {"c3", MAY_3}, {"c2", MAY_2}, {"c1", MAY_1}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAY_1}}));

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, commits);
    ASSERT_EQ(groups.size(), 1);
    EXPECT_EQ(groups[0].status, DuplicateStatus::Identical);
    EXPECT_EQ(groups[0].behind, 0);
    EXPECT_EQ(groups[0].files[1].lastChange, MAY_1);   // still known
}

TEST(DuplicateDriftTest, DifferentOrUnknownContentIsNotIdentical)
{
    ConfigFileCollection different;
    different.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 2000, false, 0, 0, "blob1"));
    different.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 2000, false, 0, 0, "blob2"));
    ConfigFileCollection unknown;   // e.g. an older snapshot without blob shas
    unknown.addConfig(copy("AGENTS.md"));
    unknown.addConfig(copy("CLAUDE.md"));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c1", MAY_1}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAY_1}}));

    EXPECT_EQ(findDuplicateGroups(different, commits)[0].status, DuplicateStatus::UpdatedTogether);
    EXPECT_EQ(findDuplicateGroups(unknown, commits)[0].status, DuplicateStatus::UpdatedTogether);
}

// A symlink to target, written as in the link ("../AGENTS.md").
static ConfigFile symlinkTo(const std::string& path, const std::string& target)
{
    ConfigFile file(path, ConfigType::Context, target.size(), true);
    file.setSymlinkTarget(target);
    return file;
}

TEST(DuplicateDriftTest, SymlinkTargetsAreFromTheRepoRoot)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("docs/AGENTS.md"));
    configs.addConfig(symlinkTo("docs/CLAUDE.md", "AGENTS.md"));           // same folder
    configs.addConfig(symlinkTo("docs/GEMINI.md", "../shared/AGENTS.md")); // elsewhere in the repo
    configs.addConfig(symlinkTo("docs/.cursorrules", "../../outside.md")); // outside: kept as written
    configs.addConfig(ConfigFile("docs/.claude/CLAUDE.md", ConfigType::Context, 9, true)); // unknown

    std::vector<DuplicateGroup> groups = findDuplicateGroups(configs, CommitCollection());
    ASSERT_EQ(groups.size(), 1);
    std::map<std::string, std::string> targets;
    for (const DuplicateFile& file : groups[0].files)
        targets[file.path.string()] = file.target;
    EXPECT_EQ(targets["docs/CLAUDE.md"], "docs/AGENTS.md");
    EXPECT_EQ(targets["docs/GEMINI.md"], "shared/AGENTS.md");
    EXPECT_EQ(targets["docs/.cursorrules"], "../../outside.md");
    EXPECT_EQ(targets["docs/.claude/CLAUDE.md"], "");
    EXPECT_EQ(targets["docs/AGENTS.md"], "");   // not a link
}

TEST(DuplicateDriftTest, ToJson)
{
    ConfigFileCollection configs;
    configs.addConfig(copy("AGENTS.md"));
    configs.addConfig(symlinkTo("CLAUDE.md", "AGENTS.md"));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"c1", MAY_1}}));
    commits.setFileCommits("CLAUDE.md", history({{"c1", MAY_1}}));

    const nlohmann::json j = findDuplicateGroups(configs, commits);
    const auto expected = nlohmann::json::parse(R"([{
        "folder": "", "status": "linked", "behind": 0, "complete": true,
        "files": [
            {"path": "AGENTS.md", "role": "copy", "behind": 0, "last_change": "2026-05-01T10:00:00Z"},
            {"path": "CLAUDE.md", "role": "symlink", "behind": 0, "last_change": "2026-05-01T10:00:00Z",
             "target": "AGENTS.md"}
        ]
    }])");
    EXPECT_EQ(j, expected);
}
