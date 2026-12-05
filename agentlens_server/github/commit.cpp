#include "commit.h"
#include "request.h"

using namespace std;

void getGitHubCommits(nlohmann::json body, std::vector<GitHubCommit>& commits, std::string filename)
{
    for (const auto& commit : body)
    {
        if (commit.contains("sha") && commit["sha"].is_string() &&
            commit.contains("commit") && commit["commit"].contains("author") &&
            commit["commit"]["author"].contains("date") && commit["commit"]["author"]["date"].is_string())
        {
            GitHubCommit ghCommit;
            ghCommit.sha = commit["sha"].get<std::string>();
            ghCommit.date = commit["commit"]["author"]["date"].get<std::string>();
            commits.push_back(ghCommit);
        }
    }
}

void to_json(nlohmann::json j, const GitHubCommit& commit)
{
    j["sha"] = commit.sha;
    j["date"] = commit.date;
}