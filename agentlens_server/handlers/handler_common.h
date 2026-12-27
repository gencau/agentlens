#pragma once

#include "../github/request.h"
#include "../snapshot/repo_snapshot.h"

#include <filesystem>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

// What every request handler uses: replies, the snapshot of the commit asked about, and
// results saved before.

class JsonSnapshotStore;

// What a handler returns to main.cpp.
struct ApiResponse
{
    int status = 200;
    std::string body;
    std::string contentType = "application/json";
};

// An error reply: {"error": message}. Always JSON, never HTML: the message may hold user input.
ApiResponse errorResponse(int status, const std::string &message);

// A reply with body as its JSON text.
ApiResponse jsonResponse(int status, const nlohmann::json &body);

// A file's page on GitHub at ref (a commit sha or branch), e.g.
// "https://github.com/owner/repo/blob/<ref>/docs/CLAUDE.md".
std::string fileLink(const std::string &repoName, const std::string &ref,
                     const std::filesystem::path &path);

// Fills repo with the repository's metadata and its default branch's head
// commit (sha and committer date). Returns the error reply if a request
// fails, nullopt on success.
std::optional<ApiResponse> fetchBranchHead(const std::string &repoName, GitHubRepo &repo);

// A snapshot of the branch head, fetched now. nullopt (and logged) if
// GitHub's committer date can't be read.
std::optional<RepoSnapshot> newSnapshot(const std::string &repoName, const GitHubMetadata &metadata, bool fetchComplete);

// The snapshot of commit sha, or of the default branch's head if sha is empty. Fills
// metadata (commit sha and committer date) and snap; returns the error reply if there is none.
std::optional<ApiResponse> loadSnapshot(const std::string& repoName, const std::string& sha,
                                        JsonSnapshotStore& store, GitHubMetadata& metadata,
                                        std::optional<RepoSnapshot>& snap);

// A result saved before for this commit, if it was saved with the given version.
std::optional<nlohmann::json> loadCachedResult(JsonSnapshotStore& store, const std::string& repoName,
                                               const std::string& sha, const std::filesystem::path& filename,
                                               int version);

// A config file's text, from the blob cache or from GitHub (then cached). nullopt if
// there is no blob sha, or GitHub didn't answer: then failed is set and later files
// aren't asked for.
std::optional<std::string> readConfigText(const std::string& repoName, const std::string& path,
                                          const std::string& blobSha, JsonSnapshotStore& store, bool& failed);
