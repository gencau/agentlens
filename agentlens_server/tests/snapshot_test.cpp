#include "../github/commit.h"
#include "../snapshot/repo_snapshot.h"
#include "../snapshot/store.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {

namespace fs = std::filesystem;

const auto committerDate = std::chrono::system_clock::from_time_t(0);
const auto fetchDate = committerDate + std::chrono::seconds(3661);
const std::string sha = "0123456789abcdef0123456789abcdef01234567";

// --- RepoSnapshot -----------------------------------------------------------

TEST(RepoSnapshotTest, StoresMetadataAndStartsWithEmptyCollections)
{
    const RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate, true);

    EXPECT_EQ(snapshot.getName(), "owner/repo");
    EXPECT_EQ(snapshot.getSha(), "branch-sha");
    EXPECT_EQ(snapshot.getFetchDate(), fetchDate);
    EXPECT_EQ(snapshot.getCommitterDate(), committerDate);
    EXPECT_TRUE(snapshot.getFetchComplete());
    EXPECT_FALSE(snapshot.hasCommits());
    EXPECT_TRUE(snapshot.getConfigFiles().getConfigs().empty());
}

// An empty collection still counts: commits were fetched and there were none.
TEST(RepoSnapshotTest, SettingEmptyCommitsCountsAsHavingCommits)
{
    RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate, true);
    snapshot.setCommits(CommitCollection());

    ASSERT_TRUE(snapshot.hasCommits());
    EXPECT_TRUE(snapshot.getCommits()->getFiles().empty());
}

TEST(RepoSnapshotTest, ReplacesCommitAndConfigCollections)
{
    RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate, true);
    CommitCollection oldCommits;
    oldCommits.setFileCommits("CLAUDE.md", FileCommits{{{"discarded-sha", "1970-01-01T00:00:00Z"}}, FetchStatus::Complete});
    snapshot.setCommits(std::move(oldCommits));
    ConfigFileCollection oldConfigs;
    oldConfigs.addConfig({"CLAUDE.md", ConfigType::Context, 12});
    snapshot.setConfigFileCollection(std::move(oldConfigs));

    CommitCollection newCommits;
    newCommits.setFileCommits("AGENTS.md", FileCommits{{{"new-sha", "1970-01-01T00:00:01Z"},
                                                        {"old-sha", "1970-01-01T00:00:00Z"}}, FetchStatus::Complete});
    snapshot.setCommits(std::move(newCommits));
    ConfigFileCollection newConfigs;
    newConfigs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    snapshot.setConfigFileCollection(std::move(newConfigs));

    ASSERT_TRUE(snapshot.hasCommits());
    const auto& files = snapshot.getCommits()->getFiles();
    ASSERT_EQ(files.size(), 1u);
    ASSERT_EQ(files.count("AGENTS.md"), 1u);
    const std::vector<GitHubCommit>& commits = files.at("AGENTS.md").commits;
    ASSERT_EQ(commits.size(), 2u);
    EXPECT_EQ(commits[0].sha, "new-sha");
    EXPECT_EQ(commits[0].date, "1970-01-01T00:00:01Z");
    EXPECT_EQ(commits[1].sha, "old-sha");
    EXPECT_EQ(commits[1].date, "1970-01-01T00:00:00Z");

    const auto& configs = snapshot.getConfigFiles().getConfigs();
    ASSERT_EQ(configs.size(), 1u);
    EXPECT_EQ(configs.begin()->getPath(), fs::path("AGENTS.md"));
    EXPECT_EQ(configs.begin()->getType(), ConfigType::Context);
    EXPECT_EQ(configs.begin()->getSize(), 42u);
}

// --- CommitCollection -------------------------------------------------------

TEST(CommitCollectionTest, EmptyCollectionIsCompleteAndWritesAnEmptyObject)
{
    const CommitCollection commits;
    EXPECT_TRUE(commits.isComplete());
    EXPECT_EQ(nlohmann::json(commits), nlohmann::json::object());
}

TEST(CommitCollectionTest, IsIncompleteWhenAnyFileIs)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{}, FetchStatus::Complete});
    EXPECT_TRUE(commits.isComplete());

    commits.setFileCommits("CLAUDE.md", FileCommits{{}, FetchStatus::Truncated});
    EXPECT_FALSE(commits.isComplete());
}

TEST(CommitCollectionTest, SettingAFileAgainReplacesIt)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"old", "2026-11-30T12:00:00Z"}}, FetchStatus::Truncated});
    commits.setFileCommits("AGENTS.md", FileCommits{{{"new", "2026-12-05T13:20:09Z"}}, FetchStatus::Complete});

    ASSERT_EQ(commits.getFiles().size(), 1u);
    const FileCommits& file = commits.getFiles().at("AGENTS.md");
    ASSERT_EQ(file.commits.size(), 1u);
    EXPECT_EQ(file.commits[0].sha, "new");
    EXPECT_TRUE(file.isComplete());
}

TEST(CommitCollectionTest, WritesOneEntryPerFile)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"c1", "2026-11-30T12:00:00Z"}}, FetchStatus::Complete});
    commits.setFileCommits("CLAUDE.md", FileCommits{{}, FetchStatus::Truncated});

    const auto expected = nlohmann::json::parse(R"({
        "AGENTS.md": {"status": "complete",  "complete": true,  "commits": [{"sha": "c1", "date": "2026-11-30T12:00:00Z"}]},
        "CLAUDE.md": {"status": "truncated", "complete": false, "commits": []}
    })");
    EXPECT_EQ(nlohmann::json(commits), expected);
}

TEST(CommitCollectionTest, ReadsBackWhatItWrote)
{
    CommitCollection written;
    written.setFileCommits("AGENTS.md", FileCommits{{{"c2", "2026-12-05T13:20:09Z"},
                                                     {"c1", "2026-11-30T12:00:00Z"}}, FetchStatus::Complete});
    written.setFileCommits("CLAUDE.md", FileCommits{{}, FetchStatus::Truncated});

    const std::optional<CommitCollection> read = CommitCollection::from_json(nlohmann::json(written));
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(nlohmann::json(*read), nlohmann::json(written));
    EXPECT_FALSE(read->isComplete());
}

TEST(CommitCollectionTest, RejectsMalformedJson)
{
    const char* malformed[] = {
        R"([])",                                                          // not an object
        R"({"AGENTS.md": []})",                                           // file isn't an object
        R"({"AGENTS.md": {"commits": []}})",                              // no "status" nor "complete"
        R"({"AGENTS.md": {"complete": "yes", "commits": []}})",           // "complete" isn't a bool
        R"({"AGENTS.md": {"status": "done", "commits": []}})",            // unknown status
        R"({"AGENTS.md": {"status": true, "commits": []}})",              // status isn't a string
        R"({"AGENTS.md": {"complete": true}})",                           // no "commits"
        R"({"AGENTS.md": {"complete": true, "commits": [{"sha": "c1"}]}})", // commit without date
    };
    for (const char* text : malformed)
        EXPECT_FALSE(CommitCollection::from_json(nlohmann::json::parse(text)).has_value()) << text;
}

// Snapshots from before the status: incomplete could be truncated or interrupted, so
// it's read as interrupted, which gets fetched again.
TEST(CommitCollectionTest, OldSnapshotsWithOnlyCompleteAreRead)
{
    const auto old = nlohmann::json::parse(R"({
        "AGENTS.md": {"complete": true,  "commits": []},
        "CLAUDE.md": {"complete": false, "commits": []}
    })");
    const std::optional<CommitCollection> read = CommitCollection::from_json(old);
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read->getFiles().at("AGENTS.md").status, FetchStatus::Complete);
    EXPECT_EQ(read->getFiles().at("CLAUDE.md").status, FetchStatus::Interrupted);
}

// Complete and truncated histories don't change for a sha, so only interrupted or
// missing files are fetched again.
TEST(CommitCollectionTest, OnlyInterruptedOrMissingFilesNeedFetching)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{}, FetchStatus::Complete});
    commits.setFileCommits("CLAUDE.md", FileCommits{{}, FetchStatus::Truncated});
    commits.setFileCommits("GEMINI.md", FileCommits{{}, FetchStatus::Interrupted});

    EXPECT_FALSE(commits.needsFetching("AGENTS.md"));
    EXPECT_FALSE(commits.needsFetching("CLAUDE.md"));
    EXPECT_TRUE(commits.needsFetching("GEMINI.md"));
    EXPECT_TRUE(commits.needsFetching(".cursorrules"));   // never fetched
}

// Bot accounts are marked by GitHub ("type": "Bot", "...[bot]" logins), or only by the git
// author name when GitHub couldn't match the commit to an account.
TEST(GitHubCommitTest, SkipsBotCommitsWhenAsked)
{
    const auto body = nlohmann::json::parse(R"([
        {"sha": "c1", "author": {"login": "gen", "type": "User"},
         "commit": {"author": {"name": "Gen"}, "committer": {"date": "2026-12-01T10:00:00Z"}}},
        {"sha": "c2", "author": {"login": "dependabot[bot]", "type": "Bot"},
         "commit": {"author": {"name": "dependabot[bot]"}, "committer": {"date": "2026-12-02T10:00:00Z"}}},
        {"sha": "c3", "author": {"login": "renovate[bot]"},
         "commit": {"committer": {"date": "2026-12-03T10:00:00Z"}}},
        {"sha": "c4", "author": null,
         "commit": {"author": {"name": "github-actions[bot]"}, "committer": {"date": "2026-12-04T10:00:00Z"}}}
    ])");

    EXPECT_EQ(parseGitHubCommits(body).size(), 4u);
    const std::vector<GitHubCommit> people = parseGitHubCommits(body, /*skipBots=*/true);
    ASSERT_EQ(people.size(), 1u);
    EXPECT_EQ(people[0].sha, "c1");
}

// Reads sha and committer date from GitHub's /commits reply, skipping entries without them.
TEST(GitHubCommitTest, ReadsCommitsFromGitHubReply)
{
    const auto reply = nlohmann::json::parse(R"([
        {"sha": "c2", "commit": {"committer": {"date": "2026-12-05T13:20:09Z"}}},
        {"sha": "no-date", "commit": {"committer": {}}},
        {"sha": "c1", "commit": {"committer": {"date": "2026-11-30T12:00:00Z"}}}
    ])");

    auto commits = parseGitHubCommits(reply);

    ASSERT_EQ(commits.size(), 2u);
    EXPECT_EQ(commits[0].sha, "c2");
    EXPECT_EQ(commits[0].date, "2026-12-05T13:20:09Z");
    EXPECT_EQ(commits[1].sha, "c1");
}

TEST(GitHubCommitTest, RangeRequiresEveryParentBackToBaseIncludingBots)
{
    const std::string base(40, 'a');
    const std::string middle(40, 'b');
    nlohmann::json page = {
        {{"sha", sha}, {"parents", {{{"sha", middle}}}}},
        {{"sha", middle}, {"author", {{"type", "Bot"}}}, {"parents", {{{"sha", base}}}}}
    };
    EXPECT_EQ(linearCommitRange(page, sha, base), (std::vector<std::string>{sha, middle}));
    EXPECT_EQ(linearCommitRange(page, sha, middle), (std::vector<std::string>{sha}));
    EXPECT_TRUE(linearCommitRange(page, sha, std::string(40, 'c')).empty());
    EXPECT_TRUE(linearCommitRange(page, middle, base).empty());
    page[1]["parents"].push_back({{"sha", std::string(40, 'c')}});
    EXPECT_TRUE(linearCommitRange(page, sha, base).empty());
    page[1]["parents"] = nullptr;
    EXPECT_TRUE(linearCommitRange(page, sha, base).empty());
    page.erase(1);
    EXPECT_TRUE(linearCommitRange(page, sha, base).empty());
}

TEST(GitHubCommitTest, ARevertedRenameInvalidatesBothFoldersAndTheirParents)
{
    const auto changed = changedFolders({{{"src/new/x", "renamed", "lib/old/x"}},
                                         {{"lib/old/x", "renamed", "src/new/x"}}});
    ASSERT_TRUE(changed);
    for (const std::string path : {"", "src", "src/new", "lib", "lib/old"})
        EXPECT_EQ(changed->count(path), 1u);
    EXPECT_EQ(changed->count("src/newer"), 0u);
    EXPECT_EQ(changed->count("lib/other"), 0u);
}

TEST(GitHubCommitTest, IncompleteFileListsCannotProveFoldersUnchanged)
{
    EXPECT_FALSE(changedFolders({{{"src/file", "renamed", ""}}}));
    EXPECT_FALSE(changedFolders({{{"", "modified", ""}}}));
    const std::vector<FileChange> capped(MAX_COMMIT_FILES, {"src/file", "modified", ""});
    EXPECT_FALSE(changedFolders({capped}));
}

TEST(FileCommitsTest, GraphQLHistoryPreservesOrderAndCacheFormat)
{
    const std::string older(40, 'c');
    const nlohmann::json history = {
        {"nodes", {{{"oid", sha}, {"committedDate", "2026-12-05T13:20:09Z"}},
                   {{"oid", older}, {"committedDate", "2026-11-30T12:00:00Z"}}}},
        {"pageInfo", {{"hasNextPage", false}}}
    };
    const auto file = FileCommits::fromGraphQL(history);
    ASSERT_TRUE(file);
    const FileCommits expected{{{sha, "2026-12-05T13:20:09Z"}, {older, "2026-11-30T12:00:00Z"}}, FetchStatus::Complete};
    EXPECT_EQ(nlohmann::json(*file), nlohmann::json(expected));
}

TEST(FileCommitsTest, EmptyGraphQLHistoryRequiresExplicitEndOfHistory)
{
    nlohmann::json history = {{"nodes", nlohmann::json::array()}};
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["pageInfo"] = nlohmann::json::object();
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["pageInfo"]["hasNextPage"] = "false";
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["pageInfo"]["hasNextPage"] = false;
    const auto empty = FileCommits::fromGraphQL(history);
    ASSERT_TRUE(empty);
    EXPECT_TRUE(empty->isComplete());
    EXPECT_TRUE(empty->commits.empty());
}

TEST(FileCommitsTest, GraphQLHistoryWithMorePagesOrAMalformedNodeNeedsRest)
{
    const nlohmann::json node = {{"oid", sha}, {"committedDate", "2026-12-05T13:20:09Z"}};
    nlohmann::json history = {{"nodes", nlohmann::json::array({node})}, {"pageInfo", {{"hasNextPage", true}}}};
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["pageInfo"]["hasNextPage"] = false;
    history["nodes"].push_back(nullptr);
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["nodes"][1] = {{"oid", sha}};
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["nodes"][1]["committedDate"] = "invalid";
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
    history["nodes"][1] = node;
    history["nodes"][1]["oid"] = "";
    EXPECT_FALSE(FileCommits::fromGraphQL(history));
}

// GitHub's reply and commits.json have different shapes: each reader only
// accepts its own, so reading one with the other fails instead of guessing.
TEST(GitHubCommitTest, EachReaderOnlyAcceptsItsOwnFormat)
{
    const auto apiEntry = nlohmann::json::parse(
        R"({"sha": "c1", "commit": {"committer": {"date": "2026-11-30T12:00:00Z"}}})");
    const auto cacheEntry = nlohmann::json::parse(
        R"({"sha": "c1", "date": "2026-11-30T12:00:00Z"})");

    const auto fromApi = GitHubCommit::fromGitHubApi(apiEntry);
    ASSERT_TRUE(fromApi.has_value());
    EXPECT_EQ(fromApi->date, "2026-11-30T12:00:00Z");
    const auto fromCache = GitHubCommit::from_json(cacheEntry);
    ASSERT_TRUE(fromCache.has_value());
    EXPECT_EQ(fromCache->date, "2026-11-30T12:00:00Z");

    EXPECT_FALSE(GitHubCommit::fromGitHubApi(cacheEntry).has_value());
    EXPECT_FALSE(GitHubCommit::from_json(apiEntry).has_value());
}

// --- JsonSnapshotStore ------------------------------------------------------

RepoSnapshot makeSnapshot(const std::string& snapSha = sha, bool fetchComplete = true)
{
    RepoSnapshot snapshot("owner/repo", snapSha, fetchDate, committerDate, fetchComplete);
    ConfigFileCollection configs;
    configs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    configs.addConfig({".claude/skills/a/SKILL.md", ConfigType::Skill, 300});
    snapshot.setConfigFileCollection(std::move(configs));

    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"c2", "2026-12-05T13:20:09Z"},
                                                     {"c1", "2026-11-30T12:00:00Z"}}, FetchStatus::Complete});
    commits.setFileCommits(".claude/skills/a/SKILL.md", FileCommits{{}, FetchStatus::Complete});   // no commits in the window
    snapshot.setCommits(std::move(commits));
    return snapshot;
}

nlohmann::json readJson(const fs::path& path)
{
    std::ifstream file(path);
    return nlohmann::json::parse(file, nullptr, /*allow_exceptions=*/false);
}

class JsonSnapshotStoreTest : public testing::Test
{
protected:
    fs::path root;

    void SetUp() override
    {
        auto pattern = (fs::temp_directory_path() / "agentlens_snapshot_XXXXXX").string();
        ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
        root = pattern;
    }

    void TearDown() override
    {
        if (!root.empty())
        {
            std::error_code error;
            fs::remove_all(root, error);
            EXPECT_FALSE(error) << error.message();
        }
    }

    fs::path snapshotDir(const std::string& snapSha = sha) const { return root / "owner" / "repo" / snapSha; }
};

TEST_F(JsonSnapshotStoreTest, SaveConfigsCreatesOwnerRepoShaFolders)
{
    JsonSnapshotStore store(root);
    const auto error = store.saveConfigs(makeSnapshot());
    ASSERT_FALSE(error) << error.message();

    EXPECT_TRUE(fs::is_regular_file(snapshotDir() / "configs.json"));
    EXPECT_FALSE(fs::exists(snapshotDir() / "commits.json"));
}

TEST_F(JsonSnapshotStoreTest, SaveConfigsWritesDatesAndConfigFiles)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));

    const auto expected = nlohmann::json::parse(R"({
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "1970-01-01T00:00:00Z",
        "fetch_complete": true,
        "configs": [
            {"path": ".claude/skills/a/SKILL.md", "type": "Skill", "size": 300, "symlink": false, "written_for": [], "read_by": [], "blob_sha": "", "symlink_target": ""},
            {"path": "AGENTS.md", "type": "Context", "size": 42, "symlink": false, "written_for": [], "read_by": [], "blob_sha": "", "symlink_target": ""}
        ],
        "classification_version": )" + std::to_string(CLASSIFICATION_VERSION) + R"(
    })");
    EXPECT_EQ(readJson(snapshotDir() / "configs.json"), expected);
}

TEST_F(JsonSnapshotStoreTest, SnapshotsSavedBeforeTheRulesChangedAreNotCurrent)
{
    JsonSnapshotStore store(root);
    EXPECT_FALSE(store.isClassifiedByCurrentRules("owner/repo", sha));   // no snapshot

    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));
    EXPECT_TRUE(store.isClassifiedByCurrentRules("owner/repo", sha));

    // A configs.json written before the version was kept.
    nlohmann::json old = readJson(snapshotDir() / "configs.json");
    old.erase("classification_version");
    std::ofstream(snapshotDir() / "configs.json") << old.dump();
    EXPECT_FALSE(store.isClassifiedByCurrentRules("owner/repo", sha));
    EXPECT_TRUE(store.load("owner/repo", sha).has_value());   // still readable, e.g. for its histories
}

TEST_F(JsonSnapshotStoreTest, SaveCommitsWritesNextToConfigsWithoutTouchingThem)
{
    JsonSnapshotStore store(root);
    const RepoSnapshot snapshot = makeSnapshot();
    ASSERT_FALSE(store.saveConfigs(snapshot));
    const auto configsBefore = readJson(snapshotDir() / "configs.json");

    const auto error = store.saveCommits(snapshot);
    ASSERT_FALSE(error) << error.message();

    EXPECT_EQ(readJson(snapshotDir() / "configs.json"), configsBefore);
    const auto expected = nlohmann::json::parse(R"({
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "1970-01-01T00:00:00Z",
        "files": {
            "AGENTS.md": {"status": "complete", "complete": true, "commits": [
                {"sha": "c2", "date": "2026-12-05T13:20:09Z"},
                {"sha": "c1", "date": "2026-11-30T12:00:00Z"}
            ]},
            ".claude/skills/a/SKILL.md": {"status": "complete", "complete": true, "commits": []}
        }
    })");
    EXPECT_EQ(readJson(snapshotDir() / "commits.json"), expected);
}

TEST_F(JsonSnapshotStoreTest, SaveCommitsWorksBeforeConfigsAreSaved)
{
    JsonSnapshotStore store(root);
    const auto error = store.saveCommits(makeSnapshot());
    ASSERT_FALSE(error) << error.message();
    EXPECT_TRUE(fs::is_regular_file(snapshotDir() / "commits.json"));
}

TEST_F(JsonSnapshotStoreTest, SavingAgainReplacesThePreviousFile)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));   // 2 configs, longer file

    RepoSnapshot smaller("owner/repo", sha, fetchDate, committerDate, true);
    ConfigFileCollection one;
    one.addConfig({"CLAUDE.md", ConfigType::Context, 1});
    smaller.setConfigFileCollection(std::move(one));
    ASSERT_FALSE(store.saveConfigs(smaller));

    // Leftover bytes from the first write would make this fail to parse.
    const auto written = readJson(snapshotDir() / "configs.json");
    ASSERT_FALSE(written.is_discarded());
    EXPECT_EQ(written.at("configs").size(), 1u);
}

TEST_F(JsonSnapshotStoreTest, EachShaGetsItsOwnFolder)
{
    const std::string otherSha = "fedcba9876543210fedcba9876543210fedcba98";
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot(sha)));
    ASSERT_FALSE(store.saveConfigs(makeSnapshot(otherSha)));

    EXPECT_TRUE(fs::exists(snapshotDir(sha) / "configs.json"));
    EXPECT_TRUE(fs::exists(snapshotDir(otherSha) / "configs.json"));
}

// The store reports failures through error_code; it must not throw.
TEST_F(JsonSnapshotStoreTest, ReturnsErrorWhenFolderCannotBeCreated)
{
    const fs::path notADirectory = root / "file";
    ASSERT_TRUE(std::ofstream(notADirectory) << "x");
    JsonSnapshotStore store(notADirectory);

    std::error_code configsError, commitsError;
    EXPECT_NO_THROW(configsError = store.saveConfigs(makeSnapshot()));
    EXPECT_NO_THROW(commitsError = store.saveCommits(makeSnapshot()));
    EXPECT_TRUE(configsError);
    EXPECT_TRUE(commitsError);
}

TEST_F(JsonSnapshotStoreTest, LoadReturnsNulloptForUnknownSnapshot)
{
    JsonSnapshotStore store(root);
    EXPECT_FALSE(store.load("owner/repo", sha).has_value());
}

TEST_F(JsonSnapshotStoreTest, LoadReturnsWhatWasSaved)
{
    JsonSnapshotStore store(root);
    const RepoSnapshot saved = makeSnapshot();
    ASSERT_FALSE(store.saveConfigs(saved));
    ASSERT_FALSE(store.saveCommits(saved));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->getName(), saved.getName());
    EXPECT_EQ(loaded->getSha(), saved.getSha());
    EXPECT_EQ(loaded->getFetchDate(), saved.getFetchDate());
    EXPECT_EQ(loaded->getCommitterDate(), saved.getCommitterDate());
    EXPECT_EQ(loaded->getFetchComplete(), saved.getFetchComplete());

    const auto& savedConfigs = saved.getConfigFiles().getConfigs();
    const auto& loadedConfigs = loaded->getConfigFiles().getConfigs();
    ASSERT_EQ(loadedConfigs.size(), savedConfigs.size());
    for (auto s = savedConfigs.begin(), l = loadedConfigs.begin(); s != savedConfigs.end(); ++s, ++l)
    {
        EXPECT_EQ(l->getPath(), s->getPath());
        EXPECT_EQ(l->getType(), s->getType());
        EXPECT_EQ(l->getSize(), s->getSize());
    }

    // Comparing the JSON of both collections checks every file, flag and commit.
    EXPECT_TRUE(loaded->hasCommits());
    ASSERT_TRUE(loaded->hasCommits());
    EXPECT_EQ(nlohmann::json(*loaded->getCommits()), nlohmann::json(*saved.getCommits()));
}

TEST_F(JsonSnapshotStoreTest, LoadWithoutCommitsFileHasNoCommits)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->getConfigFiles().getConfigs().size(), 2u);
    EXPECT_FALSE(loaded->hasCommits());
}

// A commits.json with an empty list means "fetched, none found", which getcommits
// must serve from the cache instead of asking GitHub again.
TEST_F(JsonSnapshotStoreTest, LoadWithEmptyCommitsFileHasCommits)
{
    JsonSnapshotStore store(root);
    RepoSnapshot snapshot = makeSnapshot();
    snapshot.setCommits(CommitCollection());
    ASSERT_FALSE(store.saveConfigs(snapshot));
    ASSERT_FALSE(store.saveCommits(snapshot));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    ASSERT_TRUE(loaded->hasCommits());
    EXPECT_TRUE(loaded->getCommits()->getFiles().empty());
}

TEST_F(JsonSnapshotStoreTest, LoadKeepsEachFilesCompleteFlag)
{
    JsonSnapshotStore store(root);
    RepoSnapshot snapshot = makeSnapshot();
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"c1", "2026-11-30T12:00:00Z"}}, FetchStatus::Truncated});
    commits.setFileCommits("CLAUDE.md", FileCommits{{}, FetchStatus::Complete});
    snapshot.setCommits(std::move(commits));
    ASSERT_FALSE(store.saveConfigs(snapshot));
    ASSERT_FALSE(store.saveCommits(snapshot));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    ASSERT_TRUE(loaded->hasCommits());
    EXPECT_EQ(loaded->getCommits()->getFiles().at("AGENTS.md").status, FetchStatus::Truncated);
    EXPECT_EQ(loaded->getCommits()->getFiles().at("CLAUDE.md").status, FetchStatus::Complete);
    EXPECT_FALSE(loaded->getCommits()->isComplete());
}

// A commits.json that can't be read (here, the old format: one "commits" list
// with filenames) is ignored: the configs still load, and commits get refetched.
TEST_F(JsonSnapshotStoreTest, LoadIgnoresACommitsFileInTheOldFormat)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));
    ASSERT_TRUE(std::ofstream(snapshotDir() / "commits.json") << R"({
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "1970-01-01T00:00:00Z",
        "commits": [{"filename": "AGENTS.md", "sha": "c1", "date": "2026-11-30T12:00:00Z"}]
    })");

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->getConfigFiles().getConfigs().size(), 2u);
    EXPECT_FALSE(loaded->hasCommits());
}

// Commits saved for a different committer date don't belong to this snapshot.
TEST_F(JsonSnapshotStoreTest, LoadIgnoresCommitsWithADifferentCommitterDate)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));
    ASSERT_TRUE(std::ofstream(snapshotDir() / "commits.json") << R"({
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "2000-01-01T00:00:00Z",
        "files": {}
    })");

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_FALSE(loaded->hasCommits());
}

TEST_F(JsonSnapshotStoreTest, LoadKeepsAnIncompleteFlag)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot(sha, /*fetchComplete=*/false)));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_FALSE(loaded->getFetchComplete());
}

// Snapshots saved before the flag existed have no "fetch_complete". They load,
// and count as incomplete so the next analysis fetches the tree again.
TEST_F(JsonSnapshotStoreTest, LoadTreatsAMissingFlagAsIncomplete)
{
    fs::create_directories(snapshotDir());
    ASSERT_TRUE(std::ofstream(snapshotDir() / "configs.json") << R"({
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "1970-01-01T00:00:00Z",
        "configs": [{"path": "AGENTS.md", "type": "Context", "size": 42}]
    })");

    JsonSnapshotStore store(root);
    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_FALSE(loaded->getFetchComplete());
    EXPECT_EQ(loaded->getConfigFiles().getConfigs().size(), 1u);
}

TEST_F(JsonSnapshotStoreTest, LoadRejectsACorruptFile)
{
    fs::create_directories(snapshotDir());
    ASSERT_TRUE(std::ofstream(snapshotDir() / "configs.json") << "{not json");

    JsonSnapshotStore store(root);
    EXPECT_FALSE(store.load("owner/repo", sha).has_value());
}

// The latest snapshot with histories: by commit date, not by when it was saved.
TEST_F(JsonSnapshotStoreTest, LatestWithCommitsIsTheNewestCommitThatHasThem)
{
    const std::string older = "1111111111111111111111111111111111111111";
    const std::string newer = "2222222222222222222222222222222222222222";
    const std::string newest = "3333333333333333333333333333333333333333";
    JsonSnapshotStore store(root);

    // Saved newest first; the newest has no commits yet.
    ASSERT_FALSE(store.saveConfigs(RepoSnapshot("owner/repo", newest, fetchDate, committerDate + std::chrono::hours(3), true)));
    CommitCollection commits = *makeSnapshot(newer).getCommits();   // setCommits moves it
    RepoSnapshot newerDated("owner/repo", newer, fetchDate, committerDate + std::chrono::hours(2), true);
    newerDated.setCommits(std::move(commits));
    ASSERT_FALSE(store.saveConfigs(newerDated));
    ASSERT_FALSE(store.saveCommits(newerDated));
    ASSERT_FALSE(store.saveConfigs(makeSnapshot(older)));
    ASSERT_FALSE(store.saveCommits(makeSnapshot(older)));
    ASSERT_FALSE(store.saveBlob("owner/repo", "abc", "text"));   // a "blobs" folder is not a snapshot

    const auto latest = store.loadLatestWithCommits("owner/repo", newest);
    ASSERT_TRUE(latest.has_value());
    EXPECT_EQ(latest->getSha(), newer);
    ASSERT_TRUE(latest->getCommits().has_value());
    EXPECT_EQ(latest->getCommits()->getFiles().size(), 2u);

    // Asking for newer itself: the one before it.
    EXPECT_EQ(store.loadLatestWithCommits("owner/repo", newer)->getSha(), older);

    // A newer snapshot may have histories without any code evolution analysis.
    ASSERT_FALSE(store.saveJson("owner/repo", older, "code-folders.json", nlohmann::json::object()));
    EXPECT_EQ(store.latestShaWithFile("owner/repo", newest, "code-folders.json"), older);
    EXPECT_TRUE(store.latestShaWithFile("owner/repo", older, "code-folders.json").empty());
}

TEST_F(JsonSnapshotStoreTest, LatestWithCommitsOfAnUnknownRepoIsNullopt)
{
    JsonSnapshotStore store(root);
    EXPECT_FALSE(store.loadLatestWithCommits("owner/none", sha).has_value());
}

TEST_F(JsonSnapshotStoreTest, CommitFilesAreSavedAndReadBack)
{
    JsonSnapshotStore store(root);
    const nlohmann::json files = {{"files", {{{"filename", "a.ts"}, {"status", "added"}, {"previous_filename", ""}}}}};
    ASSERT_FALSE(store.saveCommitFiles("owner/repo", sha, files));
    EXPECT_EQ(store.loadCommitFiles("owner/repo", sha), files);
    EXPECT_FALSE(store.loadCommitFiles("owner/repo", "ffffffffffffffffffffffffffffffffffffffff").has_value());
}

} // namespace
