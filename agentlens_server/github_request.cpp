#include "github_request.h"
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

static bool isResponseValid(const Result& res, GitHubMetadata& metadata)
{
    if (!res)
    {
        metadata.error = "GitHub request failed: " + httplib::to_string(res.error());
        metadata.responseStatus = 502;
        return false;
    }

    metadata.responseStatus = res->status;
    if (metadata.responseStatus != 200)
    {
        // Detect rate limits
        if ((metadata.responseStatus == 403 || metadata.responseStatus == 429) &&
            res->get_header_value("x-ratelimit-remaining") == "0")
            metadata.error = "GitHub rate limit reached";
        else
        {
            metadata.error = "GitHub returned HTTP " + std::to_string(metadata.responseStatus);
        }
        return false;
    }

    metadata.body = json::parse(res->body, nullptr, /*allow_exceptions=*/false);
    if (metadata.body.is_discarded())
    {
        metadata.error = "GitHub returned invalid JSON";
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

tuple<vector<std::string>, GitHubMetadata> getReposForOwner(const std::string& owner)
{
    vector<std::string> repos;
    GitHubMetadata metadata;
    metadata.complete = true;

    if (!isValidOwnerName(owner))
    {
        metadata.responseStatus = 400;
        metadata.error = "Invalid owner name!";
        return tuple(repos, metadata);
    }

    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    for (int page = 1; page <= MAX_REPO_PAGES; ++page)
    {
        // Most recently pushed first, so the repos people likely want are in the pages we keep.
        auto res = client.Get("/users/" + owner + "/repos?sort=pushed&per_page=" +
                              std::to_string(REPOS_PER_PAGE) + "&page=" + std::to_string(page));

        if (!isResponseValid(res, metadata))
        {
            // A failure on a later page still leaves the earlier pages usable.
            if (repos.empty())
                return tuple(repos, metadata);
            metadata.complete = false;
            break;
        }

        if (!metadata.body.is_array())
        {
            // expecting an array here
            metadata.responseStatus = 502;
            metadata.error = "GitHub returned an unexpected response";
            return tuple(repos, metadata);
        }

        for (const auto& repo : metadata.body)
        {
            if (repo.contains("name") && repo["name"].is_string())
                repos.push_back(repo["name"].get<std::string>());
        }

        // GitHub adds a Link header with rel="next" while more pages exist.
        bool hasNextPage = res->get_header_value("Link").find("rel=\"next\"") != std::string::npos;
        if (!hasNextPage)
            break;

        if (page == MAX_REPO_PAGES)
            // stopped early: the owner has more repos than we fetched
            metadata.complete = false; 
    }

    metadata.responseStatus = 200;
    // raw pages are not needed by callers
    metadata.body = nullptr; 
    return tuple(repos, metadata);
}

GitHubRepo getGitHubRepo(std::string_view repo_string)
{
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    auto res = client.Get("/repos/" + std::string(repo_string));
    GitHubMetadata metadata;

    bool valid = isResponseValid(res, metadata);
    if (valid)
        metadata.defaultBranch = metadata.body["default_branch"];

    GitHubRepo repo(std::string(repo_string), metadata);
    return repo;
}

tuple<optional<json>,GitHubMetadata> getGitHubTree(std::string_view repo_string, std::string_view default_branch)
{
    // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    initGitHubClient(client);

    auto res = client.Get("/repos/" + std::string(repo_string) + "/git/trees/" + std::string(default_branch) + "?recursive=1");

    GitHubMetadata metadata;
    bool valid = isResponseValid(res, metadata);
    if (valid)
    {
        if (!metadata.body.is_discarded())
        {
            metadata.complete = metadata.body["truncated"] == false;
            return tuple(metadata.body, metadata);
        }
        else
            metadata.error = "Invalid JSON!";
    }
    return tuple(nullopt, metadata);
}