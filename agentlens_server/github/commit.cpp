#include "commit.h"
#include "request.h"

using namespace std;

void getGitHubCommits(const nlohmann::json& body, const std::string& path, 
                      std::vector<GitHubCommit>& commits)
{
    for (const auto& commit : body)
    {
        if (commit.contains("sha") && commit["sha"].is_string() &&
            commit.contains("commit") && commit["commit"].contains("committer") &&
            commit["commit"]["committer"].contains("date") && commit["commit"]["committer"]["date"].is_string())
        {
            GitHubCommit ghCommit;
            ghCommit.filename = path;
            ghCommit.sha = commit["sha"].get<std::string>();
            ghCommit.date = commit["commit"]["committer"]["date"].get<std::string>();
            commits.push_back(ghCommit);
        }
    }
}

void to_json(nlohmann::json& j, const GitHubCommit& commit)
{
    j["filename"] = commit.filename;
    j["sha"] = commit.sha;
    j["date"] = commit.date;
}

std::optional<GitHubCommit> GitHubCommit::from_json(const nlohmann::json& j)
{
    if (!j.contains("filename") || !j["filename"].is_string() ||
        !j.contains("sha") || !j["sha"].is_string() ||
        !j.contains("date") || !j["date"].is_string())
        return std::nullopt;

    GitHubCommit commit({j["filename"], j["sha"], j["date"]});
    return commit;
}