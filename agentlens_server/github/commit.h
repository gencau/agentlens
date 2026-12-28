#pragma once

#include <nlohmann/json.hpp>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// One file in a commit: its path, how it changed ("added", "modified", "removed",
// "renamed", ...), and for a rename, the path it had before.
struct FileChange
{
    std::string filename;
    std::string status;
    std::string previousFilename;
};

// A commit with this many files may have more on another page.
constexpr size_t MAX_COMMIT_FILES = 300;

// Folders affected by a range of commits, including both sides of renames.
// nullopt if any commit's file list could be incomplete.
extern std::optional<std::set<std::string>> changedFolders(const std::vector<std::vector<FileChange>>& changes);

struct GitHubCommit
{
    std::string sha;
    std::string date;

    // Reads one entry of GitHub's /commits reply:
    // {"sha": ..., "commit": {"committer": {"date": ...}}}
    static std::optional<GitHubCommit> fromGitHubApi(const nlohmann::json& j);
    // Reads back what to_json wrote (commits.json): {"sha": ..., "date": ...}
    static std::optional<GitHubCommit> from_json(const nlohmann::json& j);
};

// How fetching a file's history ended.
// Complete: every page was fetched. Truncated: stopped at MAX_COMMIT_PAGES.
// Interrupted: a page failed or more folder pages are pending.
enum class FetchStatus { Complete, Truncated, Interrupted };

extern std::string_view toString(FetchStatus status);
extern std::optional<FetchStatus> fetchStatusFromString(std::string_view text);

struct FileCommits
{
    std::vector<GitHubCommit> commits;   // newest first, as GitHub returns them
    FetchStatus status = FetchStatus::Interrupted;

    bool isComplete() const { return status == FetchStatus::Complete; }

    // One complete GraphQL history. Return nullopt for a partial or malformed page.
    static std::optional<FileCommits> fromGraphQL(const nlohmann::json& history);
    static std::optional<FileCommits> from_json(const nlohmann::json& j);
};

// Commits for each config file, by the file's path.
// A file that isn't in the map hasn't been fetched; a file with an empty
// list was fetched and had no commits.
class CommitCollection
{
public:
    void setFileCommits(const std::string& path, FileCommits fileCommits);
    const std::map<std::string, FileCommits>& getFiles() const { return m_files; }

    // True when every file's commits were fully fetched.
    bool isComplete() const;
    // True if the file hasn't been fetched, or its fetch was interrupted.
    bool needsFetching(const std::string& path) const;

    static std::optional<CommitCollection> from_json(const nlohmann::json& j);

private:
    std::map<std::string, FileCommits> m_files;
};


// True if one entry of GitHub's /commits reply was made by a bot account
// (Dependabot, Renovate, GitHub Actions, ...).
extern bool isBotCommit(const nlohmann::json& entry);

// Reads the commits from a GitHub /commits reply, skipping malformed entries,
// and bot commits too when skipBots is true.
extern std::vector<GitHubCommit> parseGitHubCommits(const nlohmann::json& body, bool skipBots = false);

// The chain from head down to (excluding) base, or empty if missing, broken or merged.
extern std::vector<std::string> linearCommitRange(const nlohmann::json& page, const std::string& head,
                                                  const std::string& base);

extern void to_json(nlohmann::json& j, const GitHubCommit& commit);
extern void to_json(nlohmann::json& j, const FileCommits& fileCommits);
extern void to_json(nlohmann::json& j, const CommitCollection& collection);
