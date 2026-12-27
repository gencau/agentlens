#include "commit.h"
#include <filesystem>
#include "../../utils/string_utils.h"
#include "../../utils/time_utils.h"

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

// Include the path itself for a file replacing a directory or vice versa.
static void addPathAndParents(std::set<std::string>& paths, std::filesystem::path path)
{
    while (path.has_relative_path())
    {
        paths.insert(path.string());
        path = path.parent_path();
    }
}

std::optional<std::set<std::string>> changedFolders(const std::vector<std::vector<FileChange>>& changes)
{
    std::set<std::string> paths = {""};
    for (const auto& files : changes)
    {
        if (files.size() >= MAX_COMMIT_FILES)
            return std::nullopt;
        for (const FileChange& file : files)
        {
            if (file.filename.empty() || file.status.empty() ||
                (file.status == "renamed" && file.previousFilename.empty()))
                return std::nullopt;
            addPathAndParents(paths, file.filename);
            addPathAndParents(paths, file.previousFilename);
        }
    }
    return paths;
}

static bool validCommitSha(const std::string& sha)
{
    return sha.size() == 40 && sha.find_first_not_of("0123456789abcdef") == std::string::npos;
}

std::vector<std::string> linearCommitRange(const nlohmann::json& page, const std::string& head,
                                           const std::string& base)
{
    if (!page.is_array() || head == base || !validCommitSha(base))
        return {};

    std::vector<std::string> commits;
    std::string expected = head;
    for (const auto& entry : page)
    {
        if (!validCommitSha(expected) || !entry.contains("sha") || entry["sha"] != expected ||
            !entry.contains("parents") || !entry["parents"].is_array() || entry["parents"].size() != 1)
            return {};
        const auto& parent = entry["parents"][0];
        if (!parent.contains("sha") || !parent["sha"].is_string())
            return {};
        commits.push_back(expected);
        expected = parent["sha"].get<std::string>();
        if (expected == base)
            return commits;
    }
    return {};
}

std::optional<FileCommits> FileCommits::fromGraphQL(const nlohmann::json& history)
{
    if (!history.contains("nodes") || !history["nodes"].is_array() ||
        !history.contains("pageInfo") || !history["pageInfo"].contains("hasNextPage") ||
        history["pageInfo"]["hasNextPage"] != false)
        return std::nullopt;

    FileCommits result;
    for (const auto& node : history["nodes"])
    {
        if (!node.contains("oid") || !node["oid"].is_string() ||
            !node.contains("committedDate") || !node["committedDate"].is_string())
            return std::nullopt;
        GitHubCommit commit{node["oid"].get<std::string>(), node["committedDate"].get<std::string>()};
        if (!validCommitSha(commit.sha) || !fromIsoUtc(commit.date))
            return std::nullopt;
        result.commits.push_back(std::move(commit));
    }
    result.status = FetchStatus::Complete;
    return result;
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
