#include "commit.h"
#include "request.h"

using namespace std;

std::string_view toString(FetchStatus status)
{
    switch (status)
    {
        case FetchStatus::Complete:    return "complete";
        case FetchStatus::Truncated:   return "truncated";
        case FetchStatus::Interrupted: return "interrupted";
    }
    return "unknown";
}

std::optional<FetchStatus> fetchStatusFromString(std::string_view text)
{
    if (text == "complete")
        return FetchStatus::Complete;
    if (text == "truncated")
        return FetchStatus::Truncated;
    if (text == "interrupted")
        return FetchStatus::Interrupted;
    return std::nullopt;
}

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

static bool endsWith(const std::string& text, const std::string& end)
{
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// Checks "author": {"type": "Bot"}, a login ending in "[bot]", and a git author
// name ("commit": {"author": {"name": ...}}) ending in "[bot]".
bool isBotCommit(const nlohmann::json& entry)
{
    if (!entry.is_object())
        return false;

    if (entry.contains("author") && entry["author"].is_object())
    {
        const nlohmann::json& author = entry["author"];
        if (author.contains("type") && author["type"] == "Bot")
            return true;
        if (author.contains("login") && author["login"].is_string() &&
            endsWith(author["login"].get<std::string>(), "[bot]"))
            return true;
    }

    if (entry.contains("commit") && entry["commit"].is_object() &&
        entry["commit"].contains("author") && entry["commit"]["author"].is_object() &&
        entry["commit"]["author"].contains("name") && entry["commit"]["author"]["name"].is_string())
    {
        return endsWith(entry["commit"]["author"]["name"].get<std::string>(), "[bot]");
    }
    return false;
}

std::vector<GitHubCommit> parseGitHubCommits(const nlohmann::json& body, bool skipBots)
{
    std::vector<GitHubCommit> commits;
    for (const auto& entry : body)
    {
        if (skipBots && isBotCommit(entry))
            continue;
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
        if (!entry.second.isComplete())
            return false;
    }
    return true;
}

bool CommitCollection::needsFetching(const std::string& path) const
{
    auto found = m_files.find(path);
    if (found == m_files.end())
        return true;
    return found->second.status == FetchStatus::Interrupted;
}

void CommitCollection::setFileCommits(const std::string& path, FileCommits fileCommits)
{
    m_files.insert_or_assign(path, std::move(fileCommits));
}

// --- Writing JSON -----------------------------------------------------------

// {"sha": "...", "date": "..."}
void to_json(nlohmann::json& j, const GitHubCommit& commit)
{
    j["sha"] = commit.sha;
    j["date"] = commit.date;
}

// {"status": "complete", "complete": true, "commits": [...]}
// "complete" is true only when status is "complete".
void to_json(nlohmann::json& j, const FileCommits& fileCommits)
{
    j["status"] = std::string(toString(fileCommits.status));
    j["complete"] = fileCommits.isComplete();
    j["commits"] = fileCommits.commits;
}

// {"<path>": {"status": ..., "complete": ..., "commits": [...]}, ...}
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
    if (!j.is_object() || !j.contains("commits") || !j["commits"].is_array())
        return std::nullopt;

    FileCommits fileCommits;
    if (j.contains("status"))
    {
        if (!j["status"].is_string())
            return std::nullopt;
        std::optional<FetchStatus> status = fetchStatusFromString(j["status"].get<std::string>());
        if (!status)
            return std::nullopt;
        fileCommits.status = *status;
    }
    else
    {
        // No "status": read "complete", and treat an incomplete one as Interrupted.
        if (!j.contains("complete") || !j["complete"].is_boolean())
            return std::nullopt;
        fileCommits.status = j["complete"].get<bool>() ? FetchStatus::Complete : FetchStatus::Interrupted;
    }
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
