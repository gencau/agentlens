#include "repo_tree.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"

using nlohmann::json;

// The saved tree of a commit: <sha>/tree.json. Raise the version when what is saved changes.
static const std::filesystem::path TREE_FILENAME = "tree.json";
static constexpr int TREE_VERSION = 1;

// The file entries of a tree listing, with only the fields parseFilesFromJson reads.
static json fileEntries(const json& listing)
{
    json files = json::array();
    if (!listing.is_object() || !listing.contains("tree") || !listing["tree"].is_array())
        return files;

    for (const json& entry : listing["tree"])
    {
        if (!entry.is_object() || entry.value("type", "") != "blob")
            continue;
        json file;
        for (const char* key : {"path", "type", "size", "mode", "sha"})
        {
            if (entry.contains(key))
                file[key] = entry[key];
        }
        files.push_back(file);
    }
    return files;
}

std::tuple<GitHubResponse, bool> getRepoTree(const std::string& repoName, const std::string& commitSha,
                                             JsonSnapshotStore& store)
{
    std::optional<json> saved = store.loadJson(repoName, commitSha, TREE_FILENAME);
    if (saved && saved->value("version", 0) == TREE_VERSION &&
        saved->contains("tree") && (*saved)["tree"].is_array())
    {
        GitHubResponse response;
        const bool complete = saved->value("complete", false);
        response.body = std::move(*saved);
        return {response, complete};
    }

    auto [response, complete] = getGitHubTree(repoName, commitSha);
    if (!response.ok())
        return {response, complete};

    json tree;
    tree["version"] = TREE_VERSION;
    tree["complete"] = complete;
    tree["tree"] = fileEntries(response.body);
    if (std::error_code ec = store.saveJson(repoName, commitSha, TREE_FILENAME, tree))
        logLine("could not save the tree of " + repoName + "@" + commitSha + ": " + ec.message());
    response.body = std::move(tree);
    return {response, complete};
}
