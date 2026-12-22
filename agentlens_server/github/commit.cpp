#include "commit.h"
#include "request.h"

using namespace std;

// --- Reading GitHub's API reply ---------------------------------------------

std::optional<GitHubCommit> GitHubCommit::fromGitHubApi(const nlohmann::json& j)
{
    if (!j.is_object() || !j.contains("sha") || !j["sha"].is_string() ||
        !j.contains("commit") || !j["commit"].contains("committer") ||
        !j["commit"]["committer"].contains("date") ||
        !j["commit"]["committer"]["date"].is_string())
        return std::nullopt;

    GitHubCommit commit;
    commit.sha = j["sha"].get<std::string>();
    commit.date = j["commit"]["committer"]["date"].get<std::string>();
    return commit;
}

std::vector<GitHubCommit> parseGitHubCommits(const nlohmann::json& body)
{
    std::vector<GitHubCommit> commits;
    for (const auto& entry : body)
    {
        std::optional<GitHubCommit> commit = GitHubCommit::fromGitHubApi(entry);
        if (commit)
            commits.push_back(*commit);
    }
    return commits;
}

bool CommitCollection::isComplete() const
{
    for (const auto& entry : m_files)
    {
        if (!entry.second.complete)
            return false;
    }
    return true;
}

void CommitCollection::setFileCommits(const std::string& path, FileCommits fileCommits)
{
    // this moves the content of FileCommmits, if std::move was used
    // otherwise it's a copy.
    m_files.insert_or_assign(path, fileCommits);
}

void RepoCommitCollection::addCommitCollection(const std::string& filepath, CommitCollection collection)
{
    // this moves the content of CommitCollection, if std::move was used
    // otherwise it's a copy.
    m_collections.insert_or_assign(filepath, collection);
}

// --- Writing JSON -----------------------------------------------------------

// {"sha": "...", "date": "..."}
void to_json(nlohmann::json& j, const GitHubCommit& commit)
{
    j["sha"] = commit.sha;
    j["date"] = commit.date;
}

// {"complete": true, "commits": [...]}
void to_json(nlohmann::json& j, const FileCommits& fileCommits)
{
    j["complete"] = fileCommits.complete;
    j["commits"] = fileCommits.commits;
}

// {"<path>": {"complete": ..., "commits": [...]}, ...}
void to_json(nlohmann::json& j, const CommitCollection& collection)
{
    j = nlohmann::json::object();   // an empty collection is {}, not null
    for (const auto& entry : collection.getFiles())
        j[entry.first] = entry.second;
}

// --- Reading JSON -----------------------------------------------------------
// Each returns nullopt if the JSON doesn't have the expected shape.

std::optional<GitHubCommit> GitHubCommit::from_json(const nlohmann::json& j)
{
    if (!j.is_object() ||
        !j.contains("sha") || !j["sha"].is_string() ||
        !j.contains("date") || !j["date"].is_string())
        return std::nullopt;

    GitHubCommit commit;
    commit.sha = j["sha"].get<std::string>();
    commit.date = j["date"].get<std::string>();
    return commit;
}

std::optional<FileCommits> FileCommits::from_json(const nlohmann::json& j)
{
    if (!j.is_object() ||
        !j.contains("complete") || !j["complete"].is_boolean() ||
        !j.contains("commits") || !j["commits"].is_array())
        return std::nullopt;

    FileCommits fileCommits;
    fileCommits.complete = j["complete"].get<bool>();
    for (const auto& entry : j["commits"])
    {
        std::optional<GitHubCommit> commit = GitHubCommit::from_json(entry);
        if (!commit)
            return std::nullopt;
        fileCommits.commits.push_back(*commit);
    }
    return fileCommits;
}

std::optional<CommitCollection> CommitCollection::from_json(const nlohmann::json& j)
{
    if (!j.is_object())
        return std::nullopt;

    CommitCollection collection;
    for (auto it = j.begin(); it != j.end(); ++it)   // it.key() is the path
    {
        std::optional<FileCommits> fileCommits = FileCommits::from_json(it.value());
        if (!fileCommits)
            return std::nullopt;
        collection.setFileCommits(it.key(), *fileCommits);
    }
    return collection;
}
