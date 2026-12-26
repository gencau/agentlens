#include "request.h"
#include "commit.h"
#include "../logging/logging.h"
#include <httplib.h>
#include <algorithm>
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


// How many commits one path's history query returns. A path with more makes the answer
// incomplete.
constexpr int COMMITS_PER_PATH = 100;

// The most extra requests made to list a tree GitHub truncated, folder by folder.
static constexpr int MAX_TREE_REQUESTS = 100;

// GitHub lists at most 300 changed files in a comparison.
constexpr size_t MAX_COMPARE_FILES = 300;

// How many paths one GraphQL history query asks about.
constexpr size_t PATHS_PER_QUERY = 15;

// Checks the request worked and GitHub answered 200. Fills in the status and error.
static bool isStatusOk(const Result& res, GitHubResponse& response)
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
    return true;
}

// Same, and the body must be JSON: it ends up in response.body.
static bool isResponseValid(const Result& res, GitHubResponse& response)
{
    if (!isStatusOk(res, response))
        return false;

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

    // follow 301 redirects (renamed repos)
    client.set_follow_location(true);
    client.set_connection_timeout(5);
    client.set_read_timeout(10);
    // keep the connection open for the next request
    client.set_keep_alive(true);

    if (pToken && *pToken)
        client.set_bearer_token_auth(pToken);
}

// The calling thread's GitHub client, set up on first use. One per thread, because a
// client can't be used by two threads at once.
static Client& githubClient()
{
    static thread_local Client client(GITHUB_API_PREFIX);
    static thread_local bool ready = false;
    if (!ready)
    {
        initGitHubClient(client);
        ready = true;
    }
    return client;
}

// GitHub user/org names: letters, digits and single hyphens, max 39 characters.
// Also keeps anything like "../" out of the URL path.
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

    Client& client = githubClient();
    repos.m_complete = true;

    for (int page = 1; page <= MAX_REPO_PAGES; ++page)
    {
        // Most recently pushed first.
        auto res = client.Get("/users/" + owner + "/repos?sort=pushed&per_page=" +
                              std::to_string(REPOS_PER_PAGE) + "&page=" + std::to_string(page));

        if (!isResponseValid(res, response))
        {
            repos.m_complete = false;
            // A failed later page keeps the earlier pages.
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
    Client& client = githubClient();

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
    Client& client = githubClient();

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

// Gets a tree: every entry under it (recursive) or only its own entries.
static GitHubResponse fetchTree(Client& client, std::string_view repo_string, std::string_view treeSha,
                                bool recursive)
{
    std::string url = "/repos/" + std::string(repo_string) + "/git/trees/" + std::string(treeSha);
    if (recursive)
        url += "?recursive=1";

    auto res = client.Get(url);
    GitHubResponse response;
    isResponseValid(res, response);
    return response;
}

// True if the listing has a "tree" array and GitHub didn't truncate it.
static bool isTreeComplete(const json& body)
{
    return body.is_object() && body.value("truncated", true) == false &&
           body.contains("tree") && body["tree"].is_array();
}

// Appends the entries of a tree listing to `entries`, with `prefix` in front of their paths.
static void addTreeEntries(const json& listing, const std::string& prefix, json& entries)
{
    for (const json& entry : listing.at("tree"))
    {
        if (!entry.is_object() || !entry.contains("path") || !entry["path"].is_string())
            continue;
        json copy = entry;
        copy["path"] = prefix + entry["path"].get<std::string>();
        entries.push_back(copy);
    }
}

// Lists the tree `treeSha`, found at `prefix`, folder by folder: its own entries, then each
// subfolder recursively, splitting again a subfolder GitHub truncates too.
// Returns false if a request failed or more than `requestsLeft` requests were needed.
static bool listTreeInParts(Client& client, std::string_view repo_string, const std::string& treeSha,
                            const std::string& prefix, json& entries, int& requestsLeft)
{
    if (requestsLeft <= 0)
        return false;
    --requestsLeft;
    GitHubResponse folder = fetchTree(client, repo_string, treeSha, false);
    if (!folder.ok() || !isTreeComplete(folder.body))
        return false;
    addTreeEntries(folder.body, prefix, entries);

    for (const json& entry : folder.body.at("tree"))
    {
        if (!entry.is_object() || entry.value("type", "") != "tree" ||
            !entry.contains("path") || !entry["path"].is_string() ||
            !entry.contains("sha") || !entry["sha"].is_string())
            continue;

        const std::string subfolderPrefix = prefix + entry["path"].get<std::string>() + "/";
        const std::string subfolderSha = entry["sha"].get<std::string>();
        if (requestsLeft <= 0)
            return false;
        --requestsLeft;
        GitHubResponse subfolder = fetchTree(client, repo_string, subfolderSha, true);
        if (!subfolder.ok())
            return false;

        if (isTreeComplete(subfolder.body))
            addTreeEntries(subfolder.body, subfolderPrefix, entries);
        else if (!listTreeInParts(client, repo_string, subfolderSha, subfolderPrefix, entries, requestsLeft))
            return false;
    }
    return true;
}

tuple<GitHubResponse, bool> getGitHubTree(std::string_view repo_string, std::string_view commitSha)
{
    Client& client = githubClient();

    GitHubResponse response = fetchTree(client, repo_string, commitSha, true);
    if (!response.ok())
        return {response, false};
    if (isTreeComplete(response.body))
        return {response, true};

    // Truncated: list it again folder by folder. If that fails, keep the truncated listing.
    json entries = json::array();
    int requestsLeft = MAX_TREE_REQUESTS;
    if (!listTreeInParts(client, repo_string, std::string(commitSha), "", entries, requestsLeft))
    {
        logLine("tree of " + std::string(repo_string) + " is truncated: listing it folder by folder failed after " +
                std::to_string(MAX_TREE_REQUESTS - requestsLeft) + " requests");
        return {response, false};
    }

    logLine("tree of " + std::string(repo_string) + " was truncated: listed folder by folder in " +
            std::to_string(MAX_TREE_REQUESTS - requestsLeft) + " more requests");
    response.body["tree"] = std::move(entries);
    response.body["truncated"] = false;
    return {response, true};
}

// The raw media type returns the blob's bytes as is, instead of base64 inside JSON.
std::tuple<GitHubResponse, std::string> getBlobText(const std::string& repo_string,
                                                   const std::string& blobSha)
{
    Client& client = githubClient();

    // Replaces the default Accept header for this request only.
    auto res = client.Get("/repos/" + repo_string + "/git/blobs/" + blobSha,
                          Headers{{"Accept", "application/vnd.github.raw+json"}});

    GitHubResponse response;
    if (!isStatusOk(res, response))
        return {response, ""};
    return {response, res->body};
}

// A symlink's blob holds just the path it points to, e.g. "AGENTS.md" or "../AGENTS.md".
std::tuple<GitHubResponse, std::string> getSymlinkTarget(const std::string& repo_string,
                                                        const std::string& blobSha)
{
    return getBlobText(repo_string, blobSha);
}

// Every page of /commits for the given filters, up to MAX_COMMIT_PAGES. An empty path or
// since is left out of the request: no path is the whole repo, no since is all history.
static std::tuple<GitHubResponse,FileCommits> fetchCommits(const std::string& repo_string, const std::string& sha,
                                                           const std::string& path, const std::string& since,
                                                           bool skipBots)
{
    Client& client = githubClient();

    int page = 1;

    GitHubResponse response;
    FileCommits commits;
    commits.status = FetchStatus::Complete;

    for (; page <= MAX_COMMIT_PAGES; ++page)
    {
        Params params{
            {"sha", sha},
            {"per_page", std::to_string(COMMITS_PER_PAGE)},
            {"page", std::to_string(page)}
        };
        if (!path.empty())
            params.emplace("path", path);
        if (!since.empty())
            params.emplace("since", since);
        auto res = client.Get("/repos/" + repo_string + "/commits", 
                              params, Headers{});

        if (!isResponseValid(res, response))
        {
            // A failed page: keep what we have, marked Interrupted.
            commits.status = FetchStatus::Interrupted;
            if (commits.commits.empty()) // no commits at all
                return {response, commits};
            break;
        }
        if (!response.body.is_array())
            return {GitHubResponse::failure(502, "GitHub returned an invalid response."), commits};

        std::vector<GitHubCommit> pageCommits = parseGitHubCommits(response.body, skipBots);
        commits.commits.insert(commits.commits.end(),
                               std::make_move_iterator(pageCommits.begin()), // moves, not copies
                               std::make_move_iterator(pageCommits.end()));

        bool hasNextPage = res->get_header_value("Link").find("rel=\"next\"") != std::string::npos;
        if (!hasNextPage)
            break;

        if (page == MAX_COMMIT_PAGES)
            commits.status = FetchStatus::Truncated; // more commits than we fetch
    }

    response.responseStatus = 200;
    response.body = nullptr;

    return {response, commits};
}

std::tuple<GitHubResponse,FileCommits> getGitHubCommits(const std::string& repo_string, const std::string& sha,
                                                        const std::string& path)
{
    return fetchCommits(repo_string, sha, path, "", /*skipBots=*/false);
}

std::tuple<GitHubResponse,FileCommits> getFolderCommitsSince(const std::string& repo_string,
                                                             const std::string& sha,
                                                             const std::string& folder,
                                                             const std::string& since)
{
    return fetchCommits(repo_string, sha, folder, since, /*skipBots=*/true);
}

// GET /repos/{repo}/commits/{sha}:
// {"files": [{"filename": "src/new.cpp", "status": "renamed", "previous_filename": "src/old.cpp"}, ...]}
std::tuple<GitHubResponse, std::vector<FileChange>> getCommitFiles(const std::string& repo_string,
                                                                  const std::string& sha)
{
    Client& client = githubClient();

    auto res = client.Get("/repos/" + repo_string + "/commits/" + sha);
    GitHubResponse response;
    std::vector<FileChange> files;
    if (!isResponseValid(res, response))
        return {response, files};

    if (!response.body.contains("files") || !response.body["files"].is_array())
        return {GitHubResponse::failure(502, "GitHub returned a commit without files"), files};

    for (const auto& file : response.body["files"])
    {
        if (!file.contains("filename") || !file["filename"].is_string())
            continue;
        FileChange change;
        change.filename = file["filename"].get<std::string>();
        if (file.contains("status") && file["status"].is_string())
            change.status = file["status"].get<std::string>();
        if (file.contains("previous_filename") && file["previous_filename"].is_string())
            change.previousFilename = file["previous_filename"].get<std::string>();
        files.push_back(change);
    }
    response.body = nullptr;   // drop the reply: callers only need the paths
    return {response, files};
}

std::tuple<GitHubResponse, std::optional<std::set<std::string>>> getChangedFiles(const std::string& repo_string,
                                                                               const std::string& base,
                                                                               const std::string& head)
{
    Client& client = githubClient();

    // per_page=1: one commit per page; the files of the whole comparison come with page 1.
    Params params{{"per_page", "1"}};
    auto res = client.Get("/repos/" + repo_string + "/compare/" + base + "..." + head, params, Headers{});

    GitHubResponse response;
    if (!isResponseValid(res, response))
        return {response, std::nullopt};

    const nlohmann::json& body = response.body;
    const bool ahead = body.contains("status") && body["status"] == "ahead";
    if (!ahead || !body.contains("files") || !body["files"].is_array() ||
        body["files"].size() >= MAX_COMPARE_FILES)
    {
        response.body = nullptr;
        return {response, std::nullopt};
    }

    std::set<std::string> paths;
    for (const auto& file : body["files"])
    {
        if (file.contains("filename") && file["filename"].is_string())
            paths.insert(file["filename"].get<std::string>());
        if (file.contains("previous_filename") && file["previous_filename"].is_string())
            paths.insert(file["previous_filename"].get<std::string>());
    }
    response.body = nullptr;   // drop the reply: callers only need the paths
    return {response, paths};
}

// One GraphQL query asking, for each path, "pN: history(path: ..., <args>) { <fields> }"
// on the commit: the same as GET /commits?path=... Puts each path's answer in answers.
static GitHubResponse queryHistories(const std::string& owner, const std::string& name, const std::string& sha,
                                     const std::vector<std::string>& paths, const std::string& args,
                                     const std::string& fields, std::map<std::string, json>& answers)
{
    // json(...).dump() writes each string with quotes and escapes: a path can't break the query.
    std::string histories;
    for (size_t i = 0; i < paths.size(); ++i)
    {
        histories += " p" + std::to_string(i) + ": history(path: " + json(paths[i]).dump() + ", " + args +
                     ") { " + fields + " }";
    }
    const std::string query = "query { repository(owner: " + json(owner).dump() + ", name: " + json(name).dump() +
                              ") { object(oid: " + json(sha).dump() + ") { ... on Commit {" + histories + " } } } }";

    Client& client = githubClient();
    auto res = client.Post("/graphql", json{{"query", query}}.dump(), "application/json");

    GitHubResponse response;
    if (!isResponseValid(res, response))
        return response;

    // A failed GraphQL query still answers 200, with the reason in "errors".
    // value(...) gives an empty object for a missing key.
    const json& body = response.body;
    const json data = body.is_object() ? body.value("data", json::object()) : json::object();
    const json repository = data.is_object() ? data.value("repository", json::object()) : json::object();
    const json commit = repository.is_object() ? repository.value("object", json()) : json();
    if (body.contains("errors") || !commit.is_object())
        return GitHubResponse::failure(502, "GitHub could not search the history");

    for (size_t i = 0; i < paths.size(); ++i)
    {
        const std::string key = "p" + std::to_string(i);
        if (commit.contains(key) && commit[key].is_object())
            answers[paths[i]] = commit[key];
    }
    response.body = nullptr;
    return response;
}

// queryHistories for any number of paths, PATHS_PER_QUERY at a time. A failed batch is
// tried again in two halves before giving up; the answers so far are kept.
static GitHubResponse queryHistoriesInBatches(const std::string& repo_string, const std::string& sha,
                                              const std::vector<std::string>& paths, const std::string& args,
                                              const std::string& fields, std::map<std::string, json>& answers)
{
    const auto slash = repo_string.find('/');
    if (slash == std::string::npos)
        return GitHubResponse::failure(400, "invalid repository name");
    const std::string owner = repo_string.substr(0, slash);
    const std::string name = repo_string.substr(slash + 1);

    for (size_t start = 0; start < paths.size(); start += PATHS_PER_QUERY)
    {
        const size_t end = std::min(start + PATHS_PER_QUERY, paths.size());
        const std::vector<std::string> batch(paths.begin() + start, paths.begin() + end);
        GitHubResponse response = queryHistories(owner, name, sha, batch, args, fields, answers);
        if (response.ok())
            continue;

        const size_t half = batch.size() / 2;
        if (half == 0)
            return response;
        const std::vector<std::string> first(batch.begin(), batch.begin() + half);
        const std::vector<std::string> second(batch.begin() + half, batch.end());
        response = queryHistories(owner, name, sha, first, args, fields, answers);
        if (response.ok())
            response = queryHistories(owner, name, sha, second, args, fields, answers);
        if (!response.ok())
            return response;
    }
    return GitHubResponse{};
}

std::tuple<GitHubResponse, std::map<std::string, std::optional<GitHubCommit>>> getLastCommits(
    const std::string& repo_string, const std::string& sha, const std::vector<std::string>& paths)
{
    std::map<std::string, json> answers;
    GitHubResponse response = queryHistoriesInBatches(repo_string, sha, paths, "first: 1",
                                                      "nodes { oid committedDate }", answers);

    std::map<std::string, std::optional<GitHubCommit>> lastCommits;
    for (const auto& [path, answer] : answers)
    {
        if (!answer.contains("nodes") || !answer["nodes"].is_array())
            continue;   // not answered: left out of the map
        const json& nodes = answer["nodes"];
        if (nodes.empty())
        {
            lastCommits[path] = std::nullopt;   // no commit ever changed it
            continue;
        }
        const json& node = nodes[0];
        if (node.is_object() && node.contains("oid") && node["oid"].is_string() &&
            node.contains("committedDate") && node["committedDate"].is_string())
            lastCommits[path] = GitHubCommit{node["oid"].get<std::string>(), node["committedDate"].get<std::string>()};
    }
    return {response, lastCommits};
}

std::tuple<GitHubResponse, std::set<std::string>, std::vector<std::string>> getCommitsTouching(
                                                                           const std::string& repo_string,
                                                                           const std::string& sha,
                                                                           const std::vector<std::string>& paths,
                                                                           const std::string& since)
{
    std::map<std::string, json> answers;
    const std::string args = "first: " + std::to_string(COMMITS_PER_PATH) + ", since: " + json(since).dump();
    GitHubResponse response = queryHistoriesInBatches(repo_string, sha, paths, args,
                                                      "nodes { oid } pageInfo { hasNextPage }", answers);

    std::set<std::string> shas;
    std::vector<std::string> notFullyAnswered;
    for (const std::string& path : paths)
    {
        auto answer = answers.find(path);
        if (answer == answers.end())
        {
            notFullyAnswered.push_back(path);
            continue;
        }
        const json& history = answer->second;
        const bool hasNodes = history.contains("nodes") && history["nodes"].is_array();
        const bool morePages = !history.contains("pageInfo") || !history["pageInfo"].is_object() ||
                               history["pageInfo"].value("hasNextPage", true);
        if (!hasNodes || morePages)
            notFullyAnswered.push_back(path);   // more commits than one query returns
        if (!hasNodes)
            continue;
        for (const json& node : history["nodes"])
        {
            if (node.is_object() && node.contains("oid") && node["oid"].is_string())
                shas.insert(node["oid"].get<std::string>());
        }
    }
    return {response, shas, notFullyAnswered};
}


