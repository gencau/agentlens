#pragma once

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>
#include "commit.h"
#include "rate_limit.h"
#include "nlohmann/json.hpp"

// Apply the REST reserve and disconnect check to calls on this thread until the scope ends.
class BackgroundGitHubRequests
{
public:
    explicit BackgroundGitHubRequests(const std::function<bool()>& disconnected);
    ~BackgroundGitHubRequests();
    BackgroundGitHubRequests(const BackgroundGitHubRequests&) = delete;
    BackgroundGitHubRequests& operator=(const BackgroundGitHubRequests&) = delete;

private:
    std::function<bool()> m_disconnected;
    const std::function<bool()>* m_previous;
};

extern GitHubRateLimit& gitHubRateLimit();

struct GitHubResponse
{
    int responseStatus = 200;
    std::string error = "";
    nlohmann::json body;
    bool blockedLocally = false;

    bool ok() const { return responseStatus == 200; }

    static GitHubResponse failure(int status, const std::string& message)
    {
        GitHubResponse resp;
        resp.responseStatus = status;
        resp.error = message;
        return resp;
    }
};

struct GitHubMetadata
{
    std::string defaultBranch = "";
    std::string commitSha = "";
    std::string committerDate = "";
};

struct GitHubRepo
{
    GitHubRepo() {}
    GitHubRepo(const std::string& repoName, const GitHubMetadata& metadata):
        m_repoName(repoName), m_metadata(metadata) {}
    std::string m_repoName = "";
    GitHubMetadata m_metadata;
};

struct GitHubRepos
{
    bool m_complete = false;
    std::vector<std::string> m_repos;
};

extern GitHubResponse getGitHubRepo(std::string_view repo_string, GitHubRepo& repo);
// One GitHub tree request. The response can be truncated.
extern GitHubResponse fetchGitHubTree(std::string_view repo_string, std::string_view treeSha, bool recursive);
extern std::tuple<GitHubResponse, std::optional<GitHubRepos>> getReposForOwner(const std::string& owner);
extern GitHubResponse getBranchHead(std::string_view repo_string, std::string_view defaultBranch, GitHubMetadata& metadata);
// The text of a blob (a file's content in git), by its sha.
extern std::tuple<GitHubResponse, std::string> getBlobText(const std::string& repo_string,
                                                          const std::string& blobSha);
extern std::tuple<GitHubResponse, std::string> getSymlinkTarget(const std::string& repo_string,
                                                               const std::string& blobSha);
extern std::tuple<GitHubResponse,FileCommits> getGitHubCommits(const std::string& repo_string, const std::string& sha,
                                                               const std::string& path);
// Add complete single-page histories from GraphQL and return the number added.
extern size_t getConfigHistories(const std::string& repo_string, const std::string& sha,
                                 const std::vector<std::string>& paths, CommitCollection& commits);
// Recent commits back to base, including bots. Empty if a single page cannot prove a linear history.
extern std::vector<std::string> getRecentCommitRange(const std::string& repo, const std::string& head,
                                                      const std::string& base, size_t limit);
// Append a folder page without bot commits. Start at page 1 and stop when commits.isComplete().
extern GitHubResponse getFolderCommitPage(const std::string& repo, const std::string& sha, const std::string& folder,
                                          const std::string& since, size_t page, FileCommits& commits);
// Bounded history for a single path, bot commits left out.
extern std::tuple<GitHubResponse,FileCommits> getFolderCommitsSince(const std::string& repo_string,
                                                                    const std::string& sha,
                                                                    const std::string& folder,
                                                                    const std::string& since);
// The files one commit changed.
extern std::tuple<GitHubResponse, std::vector<FileChange>> getCommitFiles(const std::string& repo_string,
                                                                         const std::string& sha);
// The paths that differ between base and head (renamed files under both names). nullopt
// if head isn't ahead of base (the branch was rewritten) or GitHub cut the list short.
extern std::tuple<GitHubResponse, std::optional<std::set<std::string>>> getChangedFiles(const std::string& repo_string,
                                                                                      const std::string& base,
                                                                                      const std::string& head);
// The newest commit that changed each path, as seen from commit sha: for a path that is
// gone, the commit that removed or renamed it. A path no commit ever changed maps to
// nullopt; a path missing from the map wasn't looked up (GitHub stopped answering).
// Asks GitHub's GraphQL API, many paths per request.
extern std::tuple<GitHubResponse, std::map<std::string, std::optional<GitHubCommit>>> getLastCommits(
    const std::string& repo_string, const std::string& sha, const std::vector<std::string>& paths);
// The commits after since (ISO 8601) that changed any of paths, as seen from commit sha.
// The vector lists the paths not fully answered (more commits than one query returns):
// their other commits are missing from the set. Asks GitHub's GraphQL API, many paths per
// request.
extern std::tuple<GitHubResponse, std::set<std::string>, std::vector<std::string>> getCommitsTouching(
                                                                                const std::string& repo_string,
                                                                                const std::string& sha,
                                                                                const std::vector<std::string>& paths,
                                                                                const std::string& since);
