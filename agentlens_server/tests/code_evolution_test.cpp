#include "../analytics/code_evolution.h"
#include "../../utils/time_utils.h"

#include <gtest/gtest.h>
#include <initializer_list>
#include <utility>

namespace
{
// A history from (sha, date) pairs, newest first like GitHub's.
FileCommits history(std::initializer_list<std::pair<const char*, const char*>> commits,
                    FetchStatus status = FetchStatus::Complete)
{
    FileCommits file;
    for (const auto& [sha, date] : commits)
        file.commits.push_back(GitHubCommit{sha, date});
    file.status = status;
    return file;
}

const char* const MAR = "2025-03-10T10:00:00Z";
const char* const APR = "2025-04-10T10:00:00Z";
const char* const MAY = "2025-05-10T10:00:00Z";
const char* const JUN = "2025-06-10T10:00:00Z";
const char* const JUL = "2025-07-10T10:00:00Z";

// A scope for "folder" whose config last changed in March.
CodeScope scopeSinceMarch(const char* folder)
{
    CodeScope scope;
    scope.folder = folder;
    scope.lastConfigChange = MAR;
    return scope;
}
}

TEST(CodeEvolutionTest, ScopeIsTheFolderTheConfigAppliesTo)
{
    EXPECT_EQ(scopeOf("CLAUDE.md"), "");
    EXPECT_EQ(scopeOf(".github/copilot-instructions.md"), "");
    EXPECT_EQ(scopeOf(".claude/skills/review/SKILL.md"), "");
    EXPECT_EQ(scopeOf("packages/web/CLAUDE.md"), "packages/web");
    EXPECT_EQ(scopeOf("packages/web/.claude/rules/style.md"), "packages/web");
    EXPECT_EQ(scopeOf("packages/web/.cursor/rules/style.mdc"), "packages/web");
}

TEST(CodeEvolutionTest, KindsOfChanges)
{
    EXPECT_EQ(kindOfChange("CLAUDE.md"), ChangeKind::Config);
    EXPECT_EQ(kindOfChange("packages/web/.claude/settings.json"), ChangeKind::Config);

    EXPECT_EQ(kindOfChange("README.md"), ChangeKind::Doc);
    EXPECT_EQ(kindOfChange("docs/setup.html"), ChangeKind::Doc);
    EXPECT_EQ(kindOfChange("LICENSE"), ChangeKind::Doc);
    EXPECT_EQ(kindOfChange("notes/todo.txt"), ChangeKind::Doc);

    EXPECT_EQ(kindOfChange("package-lock.json"), ChangeKind::Lockfile);
    EXPECT_EQ(kindOfChange("services/api/go.sum"), ChangeKind::Lockfile);
    EXPECT_EQ(kindOfChange("Cargo.lock"), ChangeKind::Lockfile);

    EXPECT_EQ(kindOfChange("src/main.cpp"), ChangeKind::Source);
    EXPECT_EQ(kindOfChange("package.json"), ChangeKind::Source);    // not the lockfile
    EXPECT_EQ(kindOfChange("src/security.py"), ChangeKind::Source); // only extension-less names are docs
}

TEST(CodeEvolutionTest, OneScopePerConfigFileWithItsLastChange)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("packages/web/AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile(".claude/rules/a.md", ConfigType::Rule, 100));
    configs.addConfig(ConfigFile("packages/web/CLAUDE.md", ConfigType::Context, 100, true));  // symlink: left out
    configs.addConfig(ConfigFile("packages/api/AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));   // no history: left out
    CommitCollection commits;
    commits.setFileCommits("CLAUDE.md", history({{"c2", APR}, {"c1", MAR}}));
    commits.setFileCommits(".claude/rules/a.md", history({{"c3", MAY}}));
    commits.setFileCommits("packages/web/AGENTS.md", history({{"c1", MAR}}));
    commits.setFileCommits("packages/web/CLAUDE.md", history({{"c1", MAR}}));
    commits.setFileCommits("packages/api/AGENTS.md", history({}));   // no commits: left out

    std::vector<CodeScope> scopes = findCodeScopes(configs, commits, *fromIsoUtc(JUL));
    ASSERT_EQ(scopes.size(), 3);
    // The root first, each file with its own last change.
    EXPECT_EQ(scopes[0].config, ".claude/rules/a.md");
    EXPECT_EQ(scopes[0].folder, "");
    EXPECT_EQ(scopes[0].lastConfigChange, MAY);
    EXPECT_EQ(scopes[1].config, "CLAUDE.md");
    EXPECT_EQ(scopes[1].folder, "");
    EXPECT_EQ(scopes[1].lastConfigChange, APR);
    EXPECT_EQ(scopes[2].config, "packages/web/AGENTS.md");
    EXPECT_EQ(scopes[2].folder, "packages/web");
    EXPECT_EQ(scopes[2].lastConfigChange, MAR);
    EXPECT_TRUE(scopes[0].complete);
}

TEST(CodeEvolutionTest, SharedFolderCountsFromTheLaterOfTheEditAndTheSnapshotWindow)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"old", MAR}}));
    commits.setFileCommits("CLAUDE.md", history({{"recent", JUN}}));

    auto scopes = findCodeScopes(configs, commits, *fromIsoUtc("2026-04-10T10:00:00Z"));
    ASSERT_EQ(scopes.size(), 2);
    EXPECT_EQ(scopes[0].since(), APR);
    EXPECT_EQ(scopes[1].since(), JUN);
    const FileCommits folder = history({{"a", JUL}, {"recent", JUN}, {"b", MAY}, {"boundary", APR}, {"old", MAR}});
    for (CodeScope& scope : scopes)
        countCodeChanges(scope, folder, {}, {"a", "recent", "b", "boundary", "old"});

    const nlohmann::json older = scopes[0];
    EXPECT_EQ(older.at("last_config_change"), MAR);
    EXPECT_EQ(older.at("window_start"), APR);
    EXPECT_EQ(older.at("window_days"), 365);
    EXPECT_EQ(older.at("code_commits"), 3);
    EXPECT_EQ(older.at("first_code_change"), MAY);
    EXPECT_TRUE(scopes[0].complete);
    EXPECT_EQ(scopes[1].codeCommits, 1);
    EXPECT_FALSE(nlohmann::json(scopes[1]).contains("window_start"));
}

TEST(CodeEvolutionTest, WindowSpansExactly365DaysAcrossLeapDay)
{
    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("AGENTS.md", ConfigType::Context, 100));
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", history({{"old", "2023-01-01T00:00:00Z"}}));

    auto scopes = findCodeScopes(configs, commits, *fromIsoUtc("2025-02-28T12:34:56Z"));
    ASSERT_EQ(scopes.size(), 1);
    EXPECT_EQ(scopes[0].since(), "2024-02-29T12:34:56Z");
    countCodeChanges(scopes[0], history({}), {});
    EXPECT_TRUE(scopes[0].complete);
    EXPECT_EQ(scopes[0].codeCommits, 0);
}

TEST(CodeEvolutionTest, MoreFolderPagesLeaveOnlyOlderWindowsPending)
{
    const FileCommits partial = history({{"new", JUL}, {"older", MAY}}, FetchStatus::Interrupted);
    CodeScope older = scopeSinceMarch("");
    older.windowStart = APR;
    CodeScope recent = scopeSinceMarch("");
    recent.lastConfigChange = JUN;
    countCodeChanges(older, partial, {}, {"new", "older"});
    countCodeChanges(recent, partial, {}, {"new", "older"});
    EXPECT_FALSE(older.complete);
    EXPECT_FALSE(older.cutOff);
    EXPECT_EQ(older.codeCommits, 2);
    EXPECT_TRUE(recent.complete);
    EXPECT_EQ(recent.codeCommits, 1);
}

// Only context files and rules are compared with the code; the other types are used on
// demand or configure the agent.
TEST(CodeEvolutionTest, OnlyContextFilesAndRulesAreCompared)
{
    EXPECT_TRUE(isComparedWithCode(ConfigType::Context));
    EXPECT_TRUE(isComparedWithCode(ConfigType::Rule));
    for (ConfigType type : {ConfigType::Command, ConfigType::Subagent, ConfigType::Skill, ConfigType::Settings,
                            ConfigType::Hook, ConfigType::MCP, ConfigType::Plugin})
        EXPECT_FALSE(isComparedWithCode(type)) << toString(type);

    ConfigFileCollection configs;
    configs.addConfig(ConfigFile("CLAUDE.md", ConfigType::Context, 100));
    configs.addConfig(ConfigFile(".cursor/rules/db.mdc", ConfigType::Rule, 100));
    configs.addConfig(ConfigFile(".claude/commands/review.md", ConfigType::Command, 100));
    configs.addConfig(ConfigFile(".claude/agents/tester.md", ConfigType::Subagent, 100));
    configs.addConfig(ConfigFile(".claude/skills/pdf/SKILL.md", ConfigType::Skill, 100));
    configs.addConfig(ConfigFile(".claude/settings.json", ConfigType::Settings, 100));
    CommitCollection commits;
    for (const ConfigFile& config : configs.getConfigs())
        commits.setFileCommits(config.getPath().string(), history({{"c1", MAR}}));

    std::vector<CodeScope> scopes = findCodeScopes(configs, commits, *fromIsoUtc(JUL));
    ASSERT_EQ(scopes.size(), 2);
    EXPECT_EQ(scopes[0].config, ".cursor/rules/db.mdc");
    EXPECT_EQ(scopes[1].config, "CLAUDE.md");
}

// Files sharing a folder share its commits, fetched since the oldest change: a file changed
// later only counts the commits after its own change.
TEST(CodeEvolutionTest, FilesOfOneFolderCountFromTheirOwnChange)
{
    CodeScope older = scopeSinceMarch("");
    CodeScope newer = scopeSinceMarch("");
    newer.lastConfigChange = MAY;
    const FileCommits folderCommits = history({{"c3", JUN}, {"c2", APR}, {"c1", MAR}});
    const CommitFiles files = {{"c3", {"src/a.ts"}}, {"c2", {"src/b.ts"}}};

    countCodeChanges(older, folderCommits, files);
    countCodeChanges(newer, folderCommits, files);
    EXPECT_EQ(older.codeCommits, 2);
    EXPECT_EQ(newer.codeCommits, 1);
    EXPECT_EQ(newer.firstCodeChange, JUN);
}

TEST(CodeEvolutionTest, CountsOnlySourceChangesInTheFolderAfterTheConfigChange)
{
    CodeScope scope = scopeSinceMarch("packages/web");
    const FileCommits folderCommits = history({
        {"c6", JUL}, {"c5", JUN}, {"c4", MAY}, {"c3", APR}, {"c2", APR}, {"c1", MAR}});
    const CommitFiles files = {
        {"c6", {"packages/web/src/a.ts", "packages/web/src/b.ts"}},        // code
        {"c5", {"packages/web/README.md", "packages/web/package-lock.json"}}, // docs and lockfile only
        {"c4", {"packages/web/src/a.ts"}},                                 // code, same file again
        {"c3", {"packages/web/CLAUDE.md"}},                                // config only
        {"c2", {"packages/api/src/main.go", "packages/web/docs/x.html"}},  // other folder, docs
        {"c1", {"packages/web/src/old.ts"}},                               // the config change day: before
    };

    countCodeChanges(scope, folderCommits, files);
    EXPECT_EQ(scope.codeCommits, 2);
    EXPECT_EQ(scope.sourceFiles, 2);
    EXPECT_EQ(scope.firstCodeChange, MAY);
    EXPECT_EQ(scope.lastCodeChange, JUL);
    EXPECT_TRUE(scope.complete);
}

TEST(CodeEvolutionTest, RootCountsSourceChangesAnywhere)
{
    CodeScope scope = scopeSinceMarch("");
    const FileCommits folderCommits = history({{"c2", MAY}});
    const CommitFiles files = {{"c2", {"packages/api/src/main.go"}}};

    countCodeChanges(scope, folderCommits, files);
    EXPECT_EQ(scope.codeCommits, 1);
}

TEST(CodeEvolutionTest, NoCodeChangeLeavesTheDatesEmpty)
{
    CodeScope scope = scopeSinceMarch("");
    countCodeChanges(scope, history({}), CommitFiles{});
    EXPECT_EQ(scope.codeCommits, 0);
    EXPECT_EQ(scope.firstCodeChange, "");
    EXPECT_TRUE(scope.complete);
}

TEST(CodeEvolutionTest, MissingFilesOrCutOffHistoryIsIncomplete)
{
    CodeScope missing = scopeSinceMarch("");
    countCodeChanges(missing, history({{"c2", MAY}}), CommitFiles{});   // c2's files not fetched
    EXPECT_FALSE(missing.complete);
    EXPECT_EQ(missing.codeCommits, 0);

    EXPECT_FALSE(missing.cutOff);

    CodeScope cutOff = scopeSinceMarch("");
    countCodeChanges(cutOff, history({{"c2", MAY}}, FetchStatus::Truncated), {{"c2", {"src/a.cpp"}}});
    EXPECT_FALSE(cutOff.complete);
    EXPECT_TRUE(cutOff.cutOff);
    EXPECT_EQ(cutOff.codeCommits, 1);

    // Cut off, but the commits kept go back past the file's change: none are missing.
    CodeScope reachesBack = scopeSinceMarch("");
    countCodeChanges(reachesBack, history({{"c2", MAY}, {"c1", MAR}}, FetchStatus::Truncated),
                     {{"c2", {"src/a.cpp"}}});
    EXPECT_TRUE(reachesBack.complete);
    EXPECT_FALSE(reachesBack.cutOff);
    EXPECT_EQ(reachesBack.codeCommits, 1);
}

TEST(CodeEvolutionTest, NonSourceFilesAreTheFolderDocsLockfilesAndConfigs)
{
    const std::vector<std::string> repoFiles = {
        "README.md", "packages/web/README.md", "packages/web/package-lock.json", "packages/web/CLAUDE.md",
        "packages/web/src/a.ts", "packages/web-old/notes.md", "packages/api/docs/x.md"};
    EXPECT_EQ(nonSourceFiles("packages/web", repoFiles),
              (std::vector<std::string>{"packages/web/README.md", "packages/web/package-lock.json",
                                        "packages/web/CLAUDE.md"}));
    EXPECT_TRUE(nonSourceFiles("packages/web/src", repoFiles).empty());
}

// A commit that changed none of the folder's other files is a code change, even without its
// files; the file count is then unknown.
TEST(CodeEvolutionTest, CommitsKnownToChangeCodeCountWithoutTheirFiles)
{
    CodeScope scope = scopeSinceMarch("packages/web");
    const FileCommits folderCommits = history({{"c4", JUL}, {"c3", JUN}, {"c2", MAY}});
    const CommitFiles files = {{"c3", {"packages/web/README.md"}}};   // fetched: docs only
    countCodeChanges(scope, folderCommits, files, {"c4", "c2"});
    EXPECT_EQ(scope.codeCommits, 2);
    EXPECT_EQ(scope.firstCodeChange, MAY);
    EXPECT_EQ(scope.lastCodeChange, JUL);
    EXPECT_FALSE(scope.sourceFiles.has_value());
    EXPECT_TRUE(scope.complete);
    EXPECT_TRUE(nlohmann::json(scope)["source_files"].is_null());
}

TEST(CodeEvolutionTest, ToJson)
{
    CodeScope scope = scopeSinceMarch("packages/web");
    scope.config = "packages/web/CLAUDE.md";
    countCodeChanges(scope, history({{"c2", MAY}}), {{"c2", {"packages/web/src/a.ts"}}});

    const auto expected = nlohmann::json::parse(R"({
        "path": "packages/web/CLAUDE.md", "folder": "packages/web", "globs": [],
        "last_config_change": "2025-03-10T10:00:00Z", "code_commits": 1, "source_files": 1,
        "first_code_change": "2025-05-10T10:00:00Z", "last_code_change": "2025-05-10T10:00:00Z",
        "cut_off": false, "complete": true
    })");
    EXPECT_EQ(nlohmann::json(scope), expected);
}

TEST(CodeEvolutionTest, FoldersWithoutSourceFilesHaveNoCode)
{
    const std::vector<std::string> repoFiles = {
        "CLAUDE.md", "README.md", "package-lock.json",
        "skills/review/SKILL.md", "skills/review/notes.md",   // only config and docs
        "packages/web/CLAUDE.md", "packages/web/src/app.ts",
        "docs/guide/CLAUDE.md", "docs/guide/build.py",         // under docs/: a doc
    };
    EXPECT_TRUE(hasSourceFiles("", repoFiles));
    EXPECT_TRUE(hasSourceFiles("packages", repoFiles));
    EXPECT_TRUE(hasSourceFiles("packages/web", repoFiles));
    EXPECT_FALSE(hasSourceFiles("skills/review", repoFiles));
    EXPECT_FALSE(hasSourceFiles("docs/guide", repoFiles));
    EXPECT_FALSE(hasSourceFiles("packages/we", repoFiles));    // a prefix isn't a folder

    const std::vector<std::string> configsOnly = {"AGENTS.md", ".claude/settings.json", "LICENSE"};
    EXPECT_FALSE(hasSourceFiles("", configsOnly));
}

TEST(CodeEvolutionTest, RuleGlobsAreReadFromTheFolderTheRuleAppliesTo)
{
    const std::string cursor = "---\nglobs: src/**/*.tsx, *.css\nalwaysApply: false\n---\nUse hooks.\n";
    EXPECT_EQ(ruleGlobs(cursor, "packages/web/.cursor/rules/ui.mdc"),
              (std::vector<std::string>{"packages/web/src/**/*.tsx", "packages/web/**/*.css"}));

    const std::string copilot = "---\napplyTo: \"/api/**\"\n---\nValidate input.\n";
    EXPECT_EQ(ruleGlobs(copilot, ".github/instructions/api.instructions.md"),
              (std::vector<std::string>{"api/**"}));

    const std::string claude = "---\npaths:\n  - \"./lib/\"\n---\n";
    EXPECT_EQ(ruleGlobs(claude, ".claude/rules/lib.md"), (std::vector<std::string>{"lib/**"}));

    // Cursor ignores the globs of a rule that always applies.
    const std::string always = "---\nglobs: src/**\nalwaysApply: true\n---\n";
    EXPECT_TRUE(ruleGlobs(always, ".cursor/rules/all.mdc").empty());
    EXPECT_TRUE(ruleGlobs("No frontmatter, src/**/*.ts in the text.\n", ".claude/rules/x.md").empty());
}

TEST(CodeEvolutionTest, GlobsNarrowTheSourceFilesOfAScope)
{
    CodeScope scope = scopeSinceMarch("packages/web");
    scope.globs = {"packages/web/src/**/*.tsx"};
    const std::vector<std::string> repoFiles = {
        "packages/web/src/App.tsx", "packages/web/src/ui/Button.tsx", "packages/web/src/api.ts",
        "packages/web/src/README.md", "packages/api/src/App.tsx"};

    EXPECT_EQ(sourceFilesOf(scope, repoFiles),
              (std::vector<std::string>{"packages/web/src/App.tsx", "packages/web/src/ui/Button.tsx"}));
    scope.globs.clear();
    EXPECT_EQ(sourceFilesOf(scope, repoFiles).size(), 3);   // the whole folder's source files
}

TEST(CodeEvolutionTest, RuleCountsOnlyChangesToTheFilesItsGlobsMatch)
{
    CodeScope scope = scopeSinceMarch("");
    scope.globs = {"src/api/**"};
    const FileCommits folderCommits = history({{"c3", JUN}, {"c2", MAY}});
    const CommitFiles files = {{"c3", {"src/api/client.ts"}}, {"c2", {"src/ui/App.tsx"}}};

    countCodeChanges(scope, folderCommits, files);
    EXPECT_EQ(scope.codeCommits, 1);
    EXPECT_EQ(scope.sourceFiles, 1);
    EXPECT_EQ(scope.lastCodeChange, JUN);
}

// With GitHub's list of the commits touching the matched files, the commits whose files
// aren't known are decided: those listed count, the others don't.
TEST(CodeEvolutionTest, RuleCountsTheCommitsListedAsTouchingItsFiles)
{
    CodeScope scope = scopeSinceMarch("");
    scope.globs = {"src/api/**"};
    const FileCommits folderCommits = history({{"c4", JUL}, {"c3", JUN}, {"c2", MAY}});

    countCodeChanges(scope, folderCommits, CommitFiles{}, {"c3"}, true);
    EXPECT_EQ(scope.codeCommits, 1);
    EXPECT_EQ(scope.lastCodeChange, JUN);
    EXPECT_TRUE(scope.complete);
    EXPECT_FALSE(scope.sourceFiles.has_value());

    CodeScope unlisted = scopeSinceMarch("");
    unlisted.globs = {"src/api/**"};
    countCodeChanges(unlisted, folderCommits, CommitFiles{}, {"c3"});   // the list isn't known to be full
    EXPECT_FALSE(unlisted.complete);
}
