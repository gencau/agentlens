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
    oldCommits.setFileCommits("CLAUDE.md", FileCommits{{{"discarded-sha", "1970-01-01T00:00:00Z"}}, true});
    snapshot.setCommits(std::move(oldCommits));
    ConfigFileCollection oldConfigs;
    oldConfigs.addConfig({"CLAUDE.md", ConfigType::Context, 12});
    snapshot.setConfigFileCollection(std::move(oldConfigs));

    CommitCollection newCommits;
    newCommits.setFileCommits("AGENTS.md", FileCommits{{{"new-sha", "1970-01-01T00:00:01Z"},
                                                        {"old-sha", "1970-01-01T00:00:00Z"}}, true});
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
    commits.setFileCommits("AGENTS.md", FileCommits{{}, true});
    EXPECT_TRUE(commits.isComplete());

    commits.setFileCommits("CLAUDE.md", FileCommits{{}, false});
    EXPECT_FALSE(commits.isComplete());
}

TEST(CommitCollectionTest, SettingAFileAgainReplacesIt)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"old", "2026-11-30T12:00:00Z"}}, false});
    commits.setFileCommits("AGENTS.md", FileCommits{{{"new", "2026-12-05T13:20:09Z"}}, true});

    ASSERT_EQ(commits.getFiles().size(), 1u);
    const FileCommits& file = commits.getFiles().at("AGENTS.md");
    ASSERT_EQ(file.commits.size(), 1u);
    EXPECT_EQ(file.commits[0].sha, "new");
    EXPECT_TRUE(file.complete);
}

TEST(CommitCollectionTest, WritesOneEntryPerFile)
{
    CommitCollection commits;
    commits.setFileCommits("AGENTS.md", FileCommits{{{"c1", "2026-11-30T12:00:00Z"}}, true});
    commits.setFileCommits("CLAUDE.md", FileCommits{{}, false});

    const auto expected = nlohmann::json::parse(R"({
        "AGENTS.md": {"complete": true,  "commits": [{"sha": "c1", "date": "2026-11-30T12:00:00Z"}]},
        "CLAUDE.md": {"complete": false, "commits": []}
    })");
    EXPECT_EQ(nlohmann::json(commits), expected);
}

TEST(CommitCollectionTest, ReadsBackWhatItWrote)
{
    CommitCollection written;
    written.setFileCommits("AGENTS.md", FileCommits{{{"c2", "2026-12-05T13:20:09Z"},
                                                     {"c1", "2026-11-30T12:00:00Z"}}, true});
    written.setFileCommits("CLAUDE.md", FileCommits{{}, false});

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
        R"({"AGENTS.md": {"commits": []}})",                              // no "complete"
        R"({"AGENTS.md": {"complete": "yes", "commits": []}})",           // "complete" isn't a bool
        R"({"AGENTS.md": {"complete": true}})",                           // no "commits"
        R"({"AGENTS.md": {"complete": true, "commits": [{"sha": "c1"}]}})", // commit without date
    };
    for (const char* text : malformed)
        EXPECT_FALSE(CommitCollection::from_json(nlohmann::json::parse(text)).has_value()) << text;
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
                                                     {"c1", "2026-11-30T12:00:00Z"}}, true});
    commits.setFileCommits(".claude/skills/a/SKILL.md", FileCommits{{}, true});   // no commits in the window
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
            {"path": ".claude/skills/a/SKILL.md", "type": "Skill", "size": 300},
            {"path": "AGENTS.md", "type": "Context", "size": 42}
        ]
    })");
    EXPECT_EQ(readJson(snapshotDir() / "configs.json"), expected);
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
            "AGENTS.md": {"complete": true, "commits": [
                {"sha": "c2", "date": "2026-12-05T13:20:09Z"},
                {"sha": "c1", "date": "2026-11-30T12:00:00Z"}
            ]},
            ".claude/skills/a/SKILL.md": {"complete": true, "commits": []}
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
    commits.setFileCommits("AGENTS.md", FileCommits{{{"c1", "2026-11-30T12:00:00Z"}}, false});
    commits.setFileCommits("CLAUDE.md", FileCommits{{}, true});
    snapshot.setCommits(std::move(commits));
    ASSERT_FALSE(store.saveConfigs(snapshot));
    ASSERT_FALSE(store.saveCommits(snapshot));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    ASSERT_TRUE(loaded->hasCommits());
    EXPECT_FALSE(loaded->getCommits()->getFiles().at("AGENTS.md").complete);
    EXPECT_TRUE(loaded->getCommits()->getFiles().at("CLAUDE.md").complete);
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

} // namespace
