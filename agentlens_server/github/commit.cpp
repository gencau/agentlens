#include "commit.h"
#include "request.h"

using namespace std;

void getGitHubCommits(const nlohmann::json& body, std::vector<GitHubCommit>& commits)
{
    for (const auto& commit : body)
    {
        if (commit.contains("sha") && commit["sha"].is_string() &&
            commit.contains("commit") && commit["commit"].contains("committer") &&
            commit["commit"]["committer"].contains("date") && commit["commit"]["committer"]["date"].is_string())
        {
            GitHubCommit ghCommit;
            ghCommit.sha = commit["sha"].get<std::string>();
            ghCommit.date = commit["commit"]["committer"]["date"].get<std::string>();
            commits.push_back(ghCommit);
        }
    }
}

void to_json(nlohmann::json& j, const GitHubCommit& commit)
{
    j["sha"] = commit.sha;
    j["date"] = commit.date;
}