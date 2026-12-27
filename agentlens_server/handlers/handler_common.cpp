#include "handler_common.h"

#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../utils/time_utils.h"

#include <cctype>
#include <chrono>

using nlohmann::json;

namespace
{
    // True for a commit sha as GitHub writes it: 40 lowercase hex digits.
    // It becomes part of a folder path, so nothing else may get through.
    bool isCommitSha(const std::string& sha)
    {
        if (sha.size() != 40)
            return false;
        for (char c : sha)
        {
            if (!std::isdigit(static_cast<unsigned char>(c)) && (c < 'a' || c > 'f'))
                return false;
        }
        return true;
    }
} // namespace

ApiResponse errorResponse(int status, const std::string &message)
{
    return jsonResponse(status, json{{"error", message}});
}

ApiResponse jsonResponse(int status, const json &body)
{
    return {status, body.dump(), "application/json"};
}

std::string fileLink(const std::string &repoName, const std::string &ref,
                     const std::filesystem::path &path)
{
    return "https://github.com/" + repoName + "/blob/" + ref + "/" + path.string();
}

std::optional<ApiResponse> fetchBranchHead(const std::string &repoName, GitHubRepo &repo)
{
    GitHubResponse response = getGitHubRepo(repoName, repo);
    if (!response.ok())
        return errorResponse(response.responseStatus, response.error);

    GitHubMetadata &metadata = repo.m_metadata;
    response = getBranchHead(repo.m_repoName, metadata.defaultBranch, metadata);
    if (!response.ok())
        return errorResponse(response.responseStatus, response.error);

    return std::nullopt;
}

std::optional<RepoSnapshot> newSnapshot(const std::string &repoName, const GitHubMetadata &metadata, bool fetchComplete)
{
    const auto committerDate = fromIsoUtc(metadata.committerDate);
    if (!committerDate)
    {
        logLine("not saving snapshot of " + repoName + ": unreadable committer date '" +
                metadata.committerDate + "'");
        return std::nullopt;
    }
    return RepoSnapshot(repoName, metadata.commitSha, std::chrono::system_clock::now(), 
                        *committerDate, fetchComplete);
}

std::optional<ApiResponse> loadSnapshot(const std::string& repoName, const std::string& sha,
                                        JsonSnapshotStore& store, GitHubMetadata& metadata,
                                        std::optional<RepoSnapshot>& snap)
{
    if (sha.empty())
    {
        GitHubRepo gitHubRepo;
        if (auto error = fetchBranchHead(repoName, gitHubRepo))
            return *error;
        metadata = gitHubRepo.m_metadata;
    }
    else if (isCommitSha(sha))
        metadata.commitSha = sha;
    else
        return errorResponse(400, "invalid 'sha' param");

    snap = store.load(repoName, metadata.commitSha);
    if (!snap)
        return errorResponse(404, "No analysis of " + repoName + " at commit " + metadata.commitSha.substr(0, 7) +
                             ". Analyze the repository again.");
    metadata.committerDate = toIsoUtc(snap->getCommitterDate());
    return std::nullopt;
}

std::optional<json> loadCachedResult(JsonSnapshotStore& store, const std::string& repoName,
                                     const std::string& sha, const std::filesystem::path& filename,
                                     int version)
{
    auto cached = store.loadJson(repoName, sha, filename);
    if (!cached || cached->value("version", 0) != version)
        return std::nullopt;   // never saved, or saved by older rules
    return cached;
}

std::optional<std::string> readConfigText(const std::string& repoName, const std::string& path,
                                          const std::string& blobSha, JsonSnapshotStore& store, bool& failed)
{
    if (blobSha.empty())
        return std::nullopt;
    if (auto cached = store.loadBlob(repoName, blobSha))
        return cached;
    if (failed)
        return std::nullopt;

    auto [response, fetched] = getBlobText(repoName, blobSha);
    if (!response.ok())
    {
        logLine("stopped reading config files of " + repoName + " at " + path + ": " + response.error);
        failed = true;
        return std::nullopt;
    }
    if (const std::error_code ec = store.saveBlob(repoName, blobSha, fetched))
        logLine("could not save blob " + blobSha + " of " + repoName + ": " + ec.message());
    return fetched;
}
