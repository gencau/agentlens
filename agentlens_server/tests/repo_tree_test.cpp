#include "../core/repo_tree.h"
#include "../snapshot/store.h"

#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>

using nlohmann::json;

namespace
{
    const std::string repo = "owner/repo";
    const std::string first(40, 'a');
    const std::string second(40, 'b');
    const std::string shared(40, 'c');
    const std::string changed(40, 'd');
    const std::string nested(40, 'e');

    using Request = std::pair<std::string, bool>;
    std::map<Request, json> replies;
    std::vector<Request> requests;

    static json file(const std::string& path)
    {
        return {{"type", "blob"}, {"path", path}, {"sha", std::string(40, 'f')}, {"mode", "100644"}, {"size", 10}};
    }

    static json folder(const std::string& path, const std::string& sha)
    {
        return {{"type", "tree"}, {"path", path}, {"sha", sha}};
    }

    static json listing(const std::vector<json>& entries, bool truncated = false)
    {
        return {{"truncated", truncated}, {"tree", entries}};
    }

    class RepoTreeTest : public testing::Test
    {
    protected:
        std::filesystem::path root;

        void SetUp() override
        {
            auto pattern = (std::filesystem::temp_directory_path() / "agentlens_tree_XXXXXX").string();
            ASSERT_NE(::mkdtemp(pattern.data()), nullptr);
            root = pattern;
            requests.clear();
            replies.clear();
            replies[{first, true}] = listing({file("cut")}, true);
            replies[{second, true}] = listing({file("cut")}, true);
        }

        void TearDown() override
        {
            if (!root.empty())
            {
                std::error_code error;
                std::filesystem::remove_all(root, error);
                EXPECT_FALSE(error) << error.message();
            }
        }
    };
}

// The test executable supplies deterministic GitHub replies for the real tree walker.
GitHubResponse fetchGitHubTree(std::string_view, std::string_view sha, bool recursive)
{
    const Request request{std::string(sha), recursive};
    requests.push_back(request);
    const auto found = replies.find(request);
    if (found == replies.end())
        return GitHubResponse::failure(502, "request failed");
    return {200, "", found->second};
}

TEST_F(RepoTreeTest, CompleteRecursiveListingKeepsTheSingleRequestPath)
{
    JsonSnapshotStore store(root);
    replies[{first, true}] = listing({folder("docs", shared), file("docs/AGENTS.md")});
    auto [response, complete] = getRepoTree(repo, first, store);
    ASSERT_TRUE(complete);
    EXPECT_EQ(response.body["tree"], json::array({file("docs/AGENTS.md")}));
    EXPECT_TRUE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Resume)));
    EXPECT_EQ(requests.size(), 1u);
}

TEST_F(RepoTreeTest, UsesTreeShaAcrossCommitsAndPrefixesAtEachLocation)
{
    JsonSnapshotStore store(root);
    replies[{first, false}] = listing({folder("old", shared), folder("src", nested)});
    replies[{shared, true}] = listing({file("docs/CLAUDE.md")});
    replies[{nested, true}] = listing({file("old.cpp")});
    ASSERT_TRUE(std::get<1>(getRepoTree(repo, first, store)));

    requests.clear();
    replies.erase({shared, true});
    replies[{second, false}] = listing({folder("new", shared), folder("copy", shared), folder("src", changed)});
    replies[{changed, true}] = listing({file("new.cpp")});
    JsonSnapshotStore reopened(root);
    auto [response, complete] = getRepoTree(repo, second, reopened);
    ASSERT_TRUE(complete);
    EXPECT_EQ(requests, (std::vector<Request>{{second, true}, {second, false}, {changed, true}}));
    EXPECT_EQ(response.body["tree"], json::array({file("new/docs/CLAUDE.md"), file("copy/docs/CLAUDE.md"),
                                                 file("src/new.cpp")}));
}

TEST_F(RepoTreeTest, InterruptedSplitRetainsOnlyCompleteListings)
{
    JsonSnapshotStore store(root);
    replies[{first, false}] = listing({folder("big", shared)});
    replies[{shared, true}] = listing({file("partial")}, true);
    replies[{shared, false}] = listing({file("AGENTS.md"), folder("nested", nested), folder("missing", changed)});
    replies[{nested, true}] = listing({file("one")});
    auto [partial, complete] = getRepoTree(repo, first, store);
    ASSERT_TRUE(partial.ok()) << partial.error;
    ASSERT_FALSE(complete);
    EXPECT_EQ(partial.body["tree"], json::array({file("cut")}));

    requests.clear();
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store)));
    EXPECT_TRUE(requests.empty());
    replies[{changed, true}] = listing({file("two")});
    auto [result, finished] = getRepoTree(repo, first, store, TreeMode::Resume);
    ASSERT_TRUE(finished);
    EXPECT_EQ(requests, (std::vector<Request>{{first, false}, {changed, true}}));
    EXPECT_EQ(result.body["tree"], json::array({file("big/AGENTS.md"), file("big/nested/one"), file("big/missing/two")}));
    requests.clear();
    EXPECT_TRUE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Resume)));
    EXPECT_TRUE(requests.empty());
}

TEST_F(RepoTreeTest, ReusesCompletedDirectoriesAfterTheRequestCap)
{
    JsonSnapshotStore store(root);
    std::vector<json> children;
    for (int i = 0; i < 105; ++i)
    {
        const std::string number = std::to_string(i);
        const std::string sha = std::string(40 - number.size(), '0') + number;
        children.push_back(folder(number, sha));
        replies[{sha, true}] = listing({file("AGENTS.md")});
    }
    replies[{first, false}] = listing(children);
    replies[{second, false}] = listing(children);
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store)));
    EXPECT_EQ(requests.size(), 101u);
    requests.clear();
    auto [response, complete] = getRepoTree(repo, second, store);
    ASSERT_TRUE(complete);
    EXPECT_EQ(requests.size(), 8u);
    EXPECT_EQ(response.body["tree"].size(), 105u);
}

TEST_F(RepoTreeTest, IsolatesRepositoriesAndRefetchesBrokenCacheEntries)
{
    JsonSnapshotStore store(root);
    replies[{first, false}] = listing({folder("src", shared)});
    replies[{shared, true}] = listing({file("valid")});
    ASSERT_TRUE(std::get<1>(getRepoTree(repo, first, store)));
    requests.clear();
    ASSERT_TRUE(std::get<1>(getRepoTree("other/repo", first, store)));
    EXPECT_EQ(requests.size(), 3u);
    ASSERT_FALSE(store.saveJson(repo, "trees", shared + ".json", {{"version", 1}, {"tree", "damaged"}}));
    replies[{second, false}] = listing({folder("src", shared)});
    requests.clear();
    EXPECT_TRUE(std::get<1>(getRepoTree(repo, second, store)));
    EXPECT_EQ(requests.size(), 3u);
}

TEST_F(RepoTreeTest, RejectsInvalidTreeIdsAndTruncatedShallowListings)
{
    JsonSnapshotStore store(root);
    replies[{first, false}] = listing({folder("bad", "../invalid")});
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store)));
    EXPECT_EQ(requests.size(), 2u);

    replies[{first, false}] = listing({folder("big", shared)});
    replies[{shared, true}] = listing({file("cut")}, true);
    replies[{shared, false}] = listing({file("cut")}, true);
    auto [response, complete] = getRepoTree(repo, first, store, TreeMode::Resume);
    ASSERT_TRUE(response.ok());
    EXPECT_FALSE(complete);
    EXPECT_FALSE(store.loadJson(repo, "trees", shared + ".json"));
    EXPECT_EQ(response.body["tree"], json::array({file("cut")}));
}

TEST_F(RepoTreeTest, PreviewReturnsBeforeWalkingAndBackgroundBatchesAdvance)
{
    JsonSnapshotStore store(root);
    TreeProgress progress;
    auto [partial, complete] = getRepoTree(repo, first, store, TreeMode::Preview, &progress);
    ASSERT_TRUE(partial.ok());
    EXPECT_FALSE(complete);
    EXPECT_EQ(requests.size(), 1u);
    EXPECT_EQ(partial.body["tree"], json::array({file("cut")}));

    std::vector<json> children;
    for (int i = 0; i < 105; ++i)
    {
        const std::string number = std::to_string(i);
        const std::string sha = std::string(40 - number.size(), '0') + number;
        children.push_back(folder(number, sha));
        replies[{sha, true}] = listing({file("AGENTS.md")});
    }
    replies[{first, false}] = listing(children);
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Resume, &progress)));
    EXPECT_TRUE(progress.more);
    EXPECT_EQ(progress.directories, 99);
    EXPECT_TRUE(progress.error.empty());
    EXPECT_EQ(requests.size(), 101u);
    auto [result, finished] = getRepoTree(repo, first, store, TreeMode::Resume, &progress);
    EXPECT_TRUE(finished);
    EXPECT_FALSE(progress.more);
    EXPECT_EQ(progress.directories, 105);
    EXPECT_EQ(result.body["tree"].size(), 105u);
}

static bool disconnected()
{
    return true;
}

TEST_F(RepoTreeTest, StopsOnDisconnectAndGitHubErrors)
{
    JsonSnapshotStore store(root);
    ASSERT_FALSE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Preview)));
    TreeProgress progress;
    progress.disconnected = disconnected;
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Resume, &progress)));
    EXPECT_FALSE(progress.more);
    EXPECT_EQ(requests.size(), 1u);

    progress.disconnected = nullptr;
    replies[{first, false}] = listing({folder("src", shared), folder("docs", changed)});
    replies[{shared, true}] = listing({file("AGENTS.md")});
    EXPECT_FALSE(std::get<1>(getRepoTree(repo, first, store, TreeMode::Resume, &progress)));
    EXPECT_FALSE(progress.more);
    EXPECT_EQ(progress.directories, 1);
    EXPECT_EQ(progress.error, "request failed");
}
