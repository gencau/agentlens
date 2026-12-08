#include "../github/commit.h"
#include "../snapshot/repo_snapshot.h"
#include "../snapshot/store.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

#include <gtest/gtest.h>

namespace {

namespace fs = std::filesystem;

const auto committerDate = std::chrono::system_clock::from_time_t(0);
const auto fetchDate = committerDate + std::chrono::seconds(3661);
const std::string sha = "0123456789abcdef0123456789abcdef01234567";

// --- RepoSnapshot -----------------------------------------------------------

TEST(RepoSnapshotTest, StoresMetadataAndStartsWithEmptyCollections)
{
    const RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate);

    EXPECT_EQ(snapshot.getName(), "owner/repo");
    EXPECT_EQ(snapshot.getSha(), "branch-sha");
    EXPECT_EQ(snapshot.getFetchDate(), fetchDate);
    EXPECT_EQ(snapshot.getCommitterDate(), committerDate);
    EXPECT_TRUE(snapshot.getCommits().empty());
    EXPECT_TRUE(snapshot.getConfigFiles().getConfigs().empty());
}

TEST(RepoSnapshotTest, ReplacesCommitAndConfigCollections)
{
    RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate);
    snapshot.setCommits({{"CLAUDE.md", "discarded-sha", "1970-01-01T00:00:00Z"}});
    ConfigFileCollection oldConfigs;
    oldConfigs.addConfig({"CLAUDE.md", ConfigType::Context, 12});
    snapshot.setConfigFileCollection(std::move(oldConfigs));

    snapshot.setCommits({{"AGENTS.md", "new-sha", "1970-01-01T00:00:01Z"},
                         {"AGENTS.md", "old-sha", "1970-01-01T00:00:00Z"}});
    ConfigFileCollection newConfigs;
    newConfigs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    snapshot.setConfigFileCollection(std::move(newConfigs));

    const auto& commits = snapshot.getCommits();
    ASSERT_EQ(commits.size(), 2u);
    EXPECT_EQ(commits[0].filename, "AGENTS.md");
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

// --- JsonSnapshotStore ------------------------------------------------------

RepoSnapshot makeSnapshot(const std::string& snapSha = sha)
{
    RepoSnapshot snapshot("owner/repo", snapSha, fetchDate, committerDate);
    ConfigFileCollection configs;
    configs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    configs.addConfig({".claude/skills/a/SKILL.md", ConfigType::Skill, 300});
    snapshot.setConfigFileCollection(std::move(configs));
    snapshot.setCommits({{"AGENTS.md", "c2", "2026-12-05T13:20:09Z"},
                        {".claude/skills/a/SKILL.md", "c1", "2026-11-30T12:00:00Z"}});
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
        "commits": [
            {"filename": "AGENTS.md", "sha": "c2", "date": "2026-12-05T13:20:09Z"},
            {"filename": ".claude/skills/a/SKILL.md", "sha": "c1", "date": "2026-11-30T12:00:00Z"}
        ]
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

    RepoSnapshot smaller("owner/repo", sha, fetchDate, committerDate);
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

    const auto& savedConfigs = saved.getConfigFiles().getConfigs();
    const auto& loadedConfigs = loaded->getConfigFiles().getConfigs();
    ASSERT_EQ(loadedConfigs.size(), savedConfigs.size());
    for (auto s = savedConfigs.begin(), l = loadedConfigs.begin(); s != savedConfigs.end(); ++s, ++l)
    {
        EXPECT_EQ(l->getPath(), s->getPath());
        EXPECT_EQ(l->getType(), s->getType());
        EXPECT_EQ(l->getSize(), s->getSize());
    }

    ASSERT_EQ(loaded->getCommits().size(), saved.getCommits().size());
    for (size_t i = 0; i < saved.getCommits().size(); ++i)
    {
        EXPECT_EQ(loaded->getCommits()[i].filename, saved.getCommits()[i].filename);
        EXPECT_EQ(loaded->getCommits()[i].sha, saved.getCommits()[i].sha);
        EXPECT_EQ(loaded->getCommits()[i].date, saved.getCommits()[i].date);
    }
}

TEST_F(JsonSnapshotStoreTest, LoadWithoutCommitsFileHasNoCommits)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(store.saveConfigs(makeSnapshot()));

    const auto loaded = store.load("owner/repo", sha);
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->getConfigFiles().getConfigs().size(), 2u);
    EXPECT_TRUE(loaded->getCommits().empty());
}

TEST_F(JsonSnapshotStoreTest, LoadRejectsACorruptFile)
{
    fs::create_directories(snapshotDir());
    ASSERT_TRUE(std::ofstream(snapshotDir() / "configs.json") << "{not json");

    JsonSnapshotStore store(root);
    EXPECT_FALSE(store.load("owner/repo", sha).has_value());
}

} // namespace
