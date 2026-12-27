#include "repo_tree.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"

#include <set>
#include <utility>
#include <vector>

using nlohmann::json;

namespace
{
    const std::filesystem::path TREE_FILENAME = "tree.json";
    constexpr int TREE_VERSION = 1;
    constexpr int DIRECTORY_VERSION = 1;
    constexpr int MAX_TREE_REQUESTS = 100;

    struct TreeWalk
    {
        const std::string& repo;
        JsonSnapshotStore& store;
        int requests = 0;
        int reused = 0;
        int saved = 0;
        TreeProgress& progress;
        std::set<std::string> ancestors;

        TreeWalk(const std::string& name, JsonSnapshotStore& cache, TreeProgress& status) :
            repo(name), store(cache), progress(status)
        {
        }
    };

    static bool validSha(const std::string& sha)
    {
        return sha.size() == 40 && sha.find_first_not_of("0123456789abcdef") == std::string::npos;
    }

    static bool hasListing(const json& body)
    {
        return body.contains("tree") && body["tree"].is_array() &&
               body.contains("truncated") && body["truncated"].is_boolean();
    }

    // Keep file metadata and, for a shallow listing, links to child trees.
    static json entriesOf(const json& listing, bool shallow)
    {
        json entries = json::array();
        for (const json& entry : listing.at("tree"))
        {
            if (!entry.contains("type") || !entry["type"].is_string() ||
                !entry.contains("path") || !entry["path"].is_string())
                return nullptr;
            if (entry["type"] != "blob" && !(shallow && entry["type"] == "tree"))
                continue;
            json item;
            for (const char* key : {"path", "type", "size", "mode", "sha"})
            {
                if (entry.contains(key))
                    item[key] = entry[key];
            }
            entries.push_back(std::move(item));
        }
        return entries;
    }

    static bool validDirectory(const json& directory)
    {
        if (!directory.contains("version") || directory["version"] != DIRECTORY_VERSION ||
            !directory.contains("tree") || !directory["tree"].is_array())
            return false;
        for (const json& entry : directory["tree"])
        {
            if (!entry.contains("path") || !entry["path"].is_string() || !entry.contains("type"))
                return false;
            if (entry["type"] != "tree" && entry["type"] != "blob")
                return false;
            if (!entry.contains("sha") || !entry["sha"].is_string() ||
                !validSha(entry["sha"].get<std::string>()))
                return false;
        }
        return true;
    }

    // Fetch a recursive listing when possible, splitting oversized directories at their children.
    static json readDirectory(TreeWalk& walk, const std::string& sha, bool root)
    {
        if (!root)
        {
            auto saved = walk.store.loadJson(walk.repo, "trees", sha + ".json");
            if (saved && validDirectory(*saved))
            {
                ++walk.reused;
                return std::move((*saved)["tree"]);
            }
        }

        bool shallow = root;
        while (walk.requests < MAX_TREE_REQUESTS)
        {
            if (walk.progress.disconnected && walk.progress.disconnected())
                return nullptr;
            ++walk.requests;
            GitHubResponse response = fetchGitHubTree(walk.repo, sha, !shallow);
            if (!response.ok() || !hasListing(response.body))
            {
                walk.progress.error = response.ok() ? "Invalid GitHub tree listing" : response.error;
                return nullptr;
            }
            if (response.body["truncated"] == true)
            {
                if (shallow)
                    return nullptr;
                shallow = true;
                continue;
            }

            json directory;
            directory["version"] = DIRECTORY_VERSION;
            directory["tree"] = entriesOf(response.body, shallow);
            if (!validDirectory(directory))
                return nullptr;
            if (!root)
            {
                const auto ec = walk.store.saveJson(walk.repo, "trees", sha + ".json", directory);
                if (ec)
                {
                    logLine("could not save directory " + sha + " of " + walk.repo + ": " + ec.message());
                    walk.progress.error = "Could not save directory listings";
                }
                else
                    ++walk.saved;
            }
            return std::move(directory["tree"]);
        }
        // Only exhausting the request budget can start another automatic batch.
        walk.progress.more = walk.saved > 0 && walk.progress.error.empty();
        return nullptr;
    }

    // Append relative file paths under this occurrence of the directory.
    static bool listTreeInParts(TreeWalk& walk, const std::string& sha, const std::string& prefix, json& files)
    {
        if (!walk.ancestors.insert(sha).second)
            return false;
        json entries = readDirectory(walk, sha, prefix.empty());
        if (entries.is_null())
            return false;

        if (!prefix.empty())
            ++walk.progress.directories;
        std::vector<std::pair<std::string, std::string>> children;
        for (json& entry : entries)
        {
            const std::string path = prefix + entry["path"].get<std::string>();
            if (entry["type"] == "blob")
            {
                entry["path"] = path;
                files.push_back(std::move(entry));
            }
            else
                children.emplace_back(path + "/", entry["sha"].get<std::string>());
        }
        for (const auto& [path, childSha] : children)
        {
            if (!listTreeInParts(walk, childSha, path, files))
                return false;
        }
        walk.ancestors.erase(sha);
        return true;
    }
}

std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store, TreeMode mode, TreeProgress* progress)
{
    TreeProgress local;
    TreeProgress& status = progress ? *progress : local;
    status.directories = 0;
    status.more = false;
    status.error.clear();
    GitHubResponse response;
    auto saved = store.loadJson(repoName, commitSha, TREE_FILENAME);
    const bool cached = saved && saved->contains("version") && (*saved)["version"] == TREE_VERSION &&
                        saved->contains("tree") && (*saved)["tree"].is_array() &&
                        saved->contains("complete") && (*saved)["complete"].is_boolean();
    if (cached)
    {
        const bool complete = saved->value("complete", false);
        response.body = std::move(*saved);
        if (complete || mode != TreeMode::Resume)
            return {std::move(response), complete};
    }
    else
    {
        response = fetchGitHubTree(repoName, commitSha, true);
        if (!response.ok())
            return {std::move(response), false};
        if (!hasListing(response.body))
            return {GitHubResponse::failure(502, "Invalid GitHub tree listing"), false};

        json tree;
        tree["version"] = TREE_VERSION;
        tree["complete"] = response.body["truncated"] == false;
        tree["tree"] = entriesOf(response.body, false);
        if (tree["tree"].is_null())
            return {GitHubResponse::failure(502, "Invalid GitHub tree entry"), false};
        response.body = std::move(tree);
    }

    bool complete = response.body.value("complete", false);
    if (!complete && mode != TreeMode::Preview)
    {
        TreeWalk walk(repoName, store, status);
        json files = json::array();
        complete = listTreeInParts(walk, commitSha, "", files);
        logLine("tree of " + repoName + (complete ? " completed" : " still truncated") + " after " +
                std::to_string(walk.requests) + " extra requests, " + std::to_string(walk.reused) +
                " directories reused");
        if (complete)
        {
            response.body["tree"] = std::move(files);
            response.body["complete"] = true;
        }
        else if (cached)
            return {std::move(response), false};
    }

    if (std::error_code ec = store.saveJson(repoName, commitSha, TREE_FILENAME, response.body))
        logLine("could not save the tree of " + repoName + "@" + commitSha + ": " + ec.message());
    return {std::move(response), complete};
}
