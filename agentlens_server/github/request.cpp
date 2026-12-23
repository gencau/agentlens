#include "request.h"
#include "commit.h"
#include <httplib.h>
#include <cctype>

using nlohmann::json;
using namespace std;
using namespace httplib;

static const std::string GITHUB_API_PREFIX = "https://api.github.com/";
static const char* pToken = std::getenv("GITHUB_TOKEN");

// Owners with more repos than this are cut off (and reported as incomplete).
static constexpr int MAX_REPO_PAGES = 3;
// GitHub's maximum
static constexpr int REPOS_PER_PAGE = 100; 
// Max owner characters
static constexpr int MAX_OWNER_CHARS = 39;

// Commit pagination
static constexpr int MAX_COMMIT_PAGES = 5;
static constexpr int COMMITS_PER_PAGE = 100;

static bool isResponseValid(const Result& res, GitHubResponse& response)
{
    if (!res)
    {
        response.error = "GitHub request failed: " + httplib::to_string(res.error());
        response.responseStatus = 502;
        return false;
    }

    response.responseStatus = res->status;
    if (response.responseStatus != 200)
    {
        // Detect rate limits
        if ((response.responseStatus == 403 || response.responseStatus == 429) &&
            res->get_header_value("x-ratelimit-remaining") == "0")
            response.error = "GitHub rate limit reached";
        else
        {
            response.error = "GitHub returned HTTP " + std::to_string(response.responseStatus);
        }
        return false;
    }

    response.body = json::parse(res->body, nullptr, /*allow_exceptions=*/false);
    if (response.body.is_discarded())
    {
        response.error = "GitHub returned invalid JSON";
        response.responseStatus = 502;
        return false;
    }

    return true;
}

static void initGitHubClient(Client& client)
{
    // Create httplib https client
    client.set_default_headers({
        {"User-Agent", "agentlens"},
        {"Accept", "application/vnd.github+json"}
    });

    // renamed repos answer with a 301 redirect
    client.set_follow_location(true);
    client.set_connection_timeout(5);
    client.set_read_timeout(10);

    if (pToken && *pToken)
        client.set_bearer_token_auth(pToken);
}

// GitHub user/org names: letters, digits and single hyphens, max 39 characters.
// Checking this also stops anything like "../" from being inserted into the URL path.
static bool isValidOwnerName(const std::string& owner)
{
    if (owner.empty() || owner.size() > MAX_OWNER_CHARS)
        return false;
    for (char c : owner)
    {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-')
            return false;
    }
    return true;
}

tuple<GitHubResponse, optional<GitHubRepos>> getReposForOwner(const std::string& owner)
{
    GitHubResponse response;
    GitHubRepos repos;

    if (!isValidOwnerName(owner))
    {
        return {GitHubResponse::failure(400, "Invalid owner name!"), std::nullopt};
    }

    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);
    repos.m_complete = true;

    for (int page = 1; page <= MAX_REPO_PAGES; ++page)
    {
        // Most recently pushed first, so the repos people likely want are in the pages we keep.
        auto res = client.Get("/users/" + owner + "/repos?sort=pushed&per_page=" +
                              std::to_string(REPOS_PER_PAGE) + "&page=" + std::to_string(page));

        if (!isResponseValid(res, response))
        {
            repos.m_complete = false;
            // A failure on a later page still leaves the earlier pages usable.
            if (repos.m_repos.empty())
                return {response, std::nullopt};
            break;
        }

        if (!response.body.is_array())
        {
            // expecting an array here
            return {GitHubResponse::failure(502, "GitHub returned an unexpected response"), std::nullopt};
        }

        for (const auto& repo : response.body)
        {
            if (repo.contains("name") && repo["name"].is_string())
                repos.m_repos.push_back(repo["name"].get<std::string>());
        }

        // GitHub adds a Link header with rel="next" while more pages exist.
        bool hasNextPage = res->get_header_value("Link").find("rel=\"next\"") != std::string::npos;
        if (!hasNextPage)
            break;

        if (page == MAX_REPO_PAGES)
            // stopped early: the owner has more repos than we fetched
            repos.m_complete = false; 
    }

    response.responseStatus = 200;
    // raw pages are not needed by callers
    response.body = nullptr; 
    return {response, repos};
}

GitHubResponse getGitHubRepo(std::string_view repo_string, GitHubRepo& repo)
{
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    auto res = client.Get("/repos/" + std::string(repo_string));
    GitHubResponse response;

    bool valid = isResponseValid(res, response);
    GitHubMetadata metadata;
    if (valid)
    {
        if (response.body.contains("default_branch"))
            metadata.defaultBranch = response.body["default_branch"];
        else
            return GitHubResponse::failure(502, "No default_branch in JSON response.");
    }

    repo.m_repoName = std::string(repo_string);
    repo.m_metadata = metadata;
    return response;
}

GitHubResponse getBranchHead(std::string_view repo_string, std::string_view defaultBranch, GitHubMetadata& metadata)
{
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    auto res = client.Get("/repos/" + std::string(repo_string) + "/branches/" + std::string(defaultBranch));

    GitHubResponse response;
    metadata.commitSha = "";
    metadata.committerDate = "";
    
    if (!isResponseValid(res, response))
        return response;

    const nlohmann::json& body = response.body;
    if (body.contains("commit") && body["commit"].contains("sha") && 
        body["commit"]["sha"].is_string())
    {
        metadata.commitSha = body["commit"]["sha"].get<std::string>();

        if (body.contains("commit") && body["commit"].contains("commit") && 
            body["commit"]["commit"].contains("committer") && 
            body["commit"]["commit"]["committer"].contains("date") &&
            body["commit"]["commit"]["committer"]["date"].is_string())
        {
            metadata.committerDate = body["commit"]["commit"]["committer"]["date"];
            response.responseStatus = 200;
            return response;
        }
    }
    return GitHubResponse::failure(502, "No commit SHA present in the response.");
}

tuple<GitHubResponse, bool> getGitHubTree(std::string_view repo_string, std::string_view commitSha)
{
    // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    auto res = client.Get("/repos/" + std::string(repo_string) + "/git/trees/" + std::string(commitSha) + "?recursive=1");

    GitHubResponse response;
    bool complete = true;
    bool valid = isResponseValid(res, response);
    if (valid)
    {
        complete = response.body["truncated"] == false;
    }
    return {response, complete};
}

std::tuple<GitHubResponse,FileCommits> getGitHubCommits(const std::string& repo_string, const std::string& sha,
                                                        const std::string& path)
{
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    int page = 1;

    GitHubResponse response;
    FileCommits commits;
    commits.complete = true;

    for (; page <= MAX_COMMIT_PAGES; ++page)
    {
        Params params{
            {"sha", sha},
            {"path", path},
            {"per_page", std::to_string(COMMITS_PER_PAGE)},
            {"page", std::to_string(page)}
        };
        auto res = client.Get("/repos/" + repo_string + "/commits", 
                              params, Headers{});

        if (!isResponseValid(res, response))
        {
            commits.complete = false;
            if (commits.commits.empty()) // no commits at all
                return {response, commits};
            break;
        }
        if (!response.body.is_array())
            return {GitHubResponse::failure(502, "GitHub returned an invalid response."), commits};

        std::vector<GitHubCommit> pageCommits = parseGitHubCommits(response.body);
        commits.commits.insert(commits.commits.end(),
                               pageCommits.begin(),
                               pageCommits.end());

        bool hasNextPage = res->get_header_value("Link").find("rel=\"next\"") != std::string::npos;
        if (!hasNextPage)
            break;

        if (page == MAX_COMMIT_PAGES)
            commits.complete = false; // there are more commits!
    }

    response.responseStatus = 200;
    response.body = nullptr;

    return {response, commits};
}