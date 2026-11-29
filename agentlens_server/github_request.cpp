#include "github_request.h"
#include <httplib.h>

using nlohmann::json;
using namespace std;
using namespace httplib;

static const std::string GITHUB_API_PREFIX = "https://api.github.com/";

std::optional<nlohmann::json> getGitHubRepo(std::string_view repo_string)
{
    // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    client.set_default_headers({
        {"User-Agent", "agentlens"},
        {"Accept", "application/vnd.github+json"}
    });

    auto res = client.Get("/repos/" + std::string(repo_string));

    try
    {
        return json::parse(res->body);
    }
    catch(const std::exception& e)
    {
        std::cerr << e.what() << '\n';
    }
    return std::nullopt;
}

std::optional<nlohmann::json> getGitHubTree(std::string_view repo_string, std::string_view default_branch)
{
        // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    client.set_default_headers({
        {"User-Agent", "agentlens"},
        {"Accept", "application/vnd.github+json"}
    });

    auto res = client.Get("/repos/" + std::string(repo_string) + "/git/trees/" + std::string(default_branch) + "?recursive=1");

    try
    {
        return json::parse(res->body);
    }
    catch(const std::exception& e)
    {
        std::cerr << e.what() << '\n';
    }
    return std::nullopt;
}