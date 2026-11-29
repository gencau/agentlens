#include "github_request.h"
#include <httplib.h>

using nlohmann::json;
using namespace std;
using namespace httplib;

static const std::string GITHUB_API_PREFIX = "https://api.github.com/";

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