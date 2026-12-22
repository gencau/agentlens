#pragma once

#include <nlohmann/json.hpp>
#include <map>
#include <optional>
#include <string>
#include <vector>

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

struct FileCommits
{
    std::vector<GitHubCommit> commits;   // newest first, as GitHub returns them
    bool complete = false;               // false if we stopped before the last page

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

    static std::optional<CommitCollection> from_json(const nlohmann::json& j);

private:
    std::map<std::string, FileCommits> m_files;
};

// Contains a commit collection for each configuration file in the repo
class RepoCommitCollection
{
public:
    void addCommitCollection(const std::string& filepath, CommitCollection collection);
    const std::map<std::string, CommitCollection>& getCollection() const { return m_collections; }

    static std::optional<RepoCommitCollection> from_json(const nlohmann::json& j);

private:
    std::map<std::string, CommitCollection> m_collections;
};

// Reads the commits from a GitHub /commits reply, skipping malformed entries.
extern std::vector<GitHubCommit> parseGitHubCommits(const nlohmann::json& body);

extern void to_json(nlohmann::json& j, const GitHubCommit& commit);
extern void to_json(nlohmann::json& j, const FileCommits& fileCommits);
extern void to_json(nlohmann::json& j, const CommitCollection& collection);
