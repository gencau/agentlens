#include "../github/commit.h"
#include "../snapshot/repo_snapshot.h"
#include "../snapshot/writer.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

#include <gtest/gtest.h>

namespace {

const auto committerDate = std::chrono::system_clock::from_time_t(0);
const auto fetchDate = committerDate + std::chrono::seconds(3661);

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
    snapshot.setCommits({{"discarded-sha", "1970-01-01T00:00:00Z"}});
    ConfigFileCollection oldConfigs;
    oldConfigs.addConfig({"CLAUDE.md", ConfigType::Context, 12});
    snapshot.setConfigFileCollection(std::move(oldConfigs));

    snapshot.setCommits({{"new-sha", "1970-01-01T00:00:01Z"},
                         {"old-sha", "1970-01-01T00:00:00Z"}});
    ConfigFileCollection newConfigs;
    newConfigs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    snapshot.setConfigFileCollection(std::move(newConfigs));

    const auto& commits = snapshot.getCommits();
    ASSERT_EQ(commits.size(), 2u);
    EXPECT_EQ(commits[0].sha, "new-sha");
    EXPECT_EQ(commits[0].date, "1970-01-01T00:00:01Z");
    EXPECT_EQ(commits[1].sha, "old-sha");
    EXPECT_EQ(commits[1].date, "1970-01-01T00:00:00Z");

    const auto& configs = snapshot.getConfigFiles().getConfigs();
    ASSERT_EQ(configs.size(), 1u);
    EXPECT_EQ(configs.begin()->getPath(), std::filesystem::path("AGENTS.md"));
    EXPECT_EQ(configs.begin()->getType(), ConfigType::Context);
    EXPECT_EQ(configs.begin()->getSize(), 42u);
}

class JsonSnapshotWriterTest : public testing::Test
{
protected:
    std::filesystem::path tempDir;

    void SetUp() override
    {
        auto pattern = (std::filesystem::temp_directory_path() / "agentlens_snapshot_XXXXXX").string();
        ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
        tempDir = pattern;
    }

    void TearDown() override
    {
        if (!tempDir.empty()) {
            std::error_code error;
            std::filesystem::remove_all(tempDir, error);
            EXPECT_FALSE(error) << error.message();
        }
    }
};

TEST_F(JsonSnapshotWriterTest, WritesSnapshotAsJson)
{
    RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate);
    snapshot.setCommits({{"commit-sha", "1970-01-01T00:00:00Z"}});
    ConfigFileCollection configs;
    configs.addConfig({"AGENTS.md", ConfigType::Context, 42});
    snapshot.setConfigFileCollection(std::move(configs));

    const auto path = tempDir / "snapshot.json";
    JsonSnapshotWriter jsonWriter(path.string());
    SnapshotWriter& writer = jsonWriter;
    const auto error = writer.write(snapshot);
    ASSERT_FALSE(error) << error.message();

    std::ifstream file(path);
    ASSERT_TRUE(file.is_open());
    const auto expected = nlohmann::json::parse(R"({
        "name": "owner/repo",
        "sha": "branch-sha",
        "fetch_date": "1970-01-01T01:01:01Z",
        "committer_date": "1970-01-01T00:00:00Z",
        "commits": [{"sha": "commit-sha", "date": "1970-01-01T00:00:00Z"}],
        "config_files": [{"path": "AGENTS.md", "type": "Context", "size": 42}]
    })");
    EXPECT_EQ(nlohmann::json::parse(file), expected);
}

TEST_F(JsonSnapshotWriterTest, TruncatesExistingFileWhenWritingEmptyCollections)
{
    const auto path = tempDir / "snapshot.json";
    ASSERT_TRUE(std::ofstream(path) << std::string(4096, 'x'));

    const RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate);
    JsonSnapshotWriter writer(path.string());
    const auto error = writer.write(snapshot);
    ASSERT_FALSE(error) << error.message();

    std::ifstream file(path);
    ASSERT_TRUE(file.is_open());
    const auto written = nlohmann::json::parse(file);
    EXPECT_EQ(written.at("commits"), nlohmann::json::array());
    EXPECT_EQ(written.at("config_files"), nlohmann::json::array());
}

TEST_F(JsonSnapshotWriterTest, ReturnsErrorWhenParentDirectoryIsMissing)
{
    const auto path = tempDir / "missing" / "snapshot.json";
    const RepoSnapshot snapshot("owner/repo", "branch-sha", fetchDate, committerDate);
    JsonSnapshotWriter writer(path.string());

    EXPECT_EQ(writer.write(snapshot), std::errc::no_such_file_or_directory);
    EXPECT_FALSE(std::filesystem::exists(path));
}

} // namespace
