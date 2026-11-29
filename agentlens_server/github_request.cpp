#include "github_request.h"
#include <httplib.h>

using nlohmann::json;
using namespace std;
using namespace httplib;

static const std::string GITHUB_API_PREFIX = "https://api.github.com/";

bool repoExists(std::string_view repo_string)
{
    // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    client.set_default_headers({
        {"User-Agent", "agentlens"},
        {"Accept", "application/vnd.github+json"}
    });

    auto res = client.Get("/repos/" + std::string(repo_string));

    return res.value().status == 200;
}

std::optional<nlohmann::json> getGitHubTree(std::string_view repo_string)
{
        // Create httplib https client
    Client client(GITHUB_API_PREFIX);
    client.set_default_headers({
        {"User-Agent", "agentlens"},
        {"Accept", "application/vnd.github+json"}
    });

    auto res = client.Get("/repos/" + std::string(repo_string) + "/git/trees/main?recursive=1");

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