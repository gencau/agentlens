#pragma once
#include <filesystem>
#include <string>
#include <optional>
#include <system_error>
#include <nlohmann/json_fwd.hpp>

class RepoSnapshot;

class SnapshotStore
{
public:
    explicit SnapshotStore() {}
    virtual ~SnapshotStore() {}
    virtual std::error_code saveConfigs(const RepoSnapshot& snap) = 0;
    virtual std::error_code saveCommits(const RepoSnapshot& snap) = 0;
    virtual std::optional<RepoSnapshot> load(const std::string& name, const std::string& sha) = 0;

};

class JsonSnapshotStore : public SnapshotStore
{
public:
    // Snapshots go to <root>/<owner>/<repo>/<sha>/. Tests pass a temp folder.
    explicit JsonSnapshotStore(std::filesystem::path root = "/tmp/agentlens");
    virtual ~JsonSnapshotStore() {}
    virtual std::error_code saveConfigs(const RepoSnapshot& snap) override;
    virtual std::error_code saveCommits(const RepoSnapshot& snap) override;
    virtual std::optional<RepoSnapshot> load(const std::string& name, const std::string& sha) override;

    // True if the snapshot's files were classified by the current rules
    // (CLASSIFICATION_VERSION). A snapshot without a version counts as 1.
    // False if there is no snapshot.
    bool isClassifiedByCurrentRules(const std::string& name, const std::string& sha);

    // Any other result for the same snapshot, e.g. "code.json": a JSON object saved in,
    // and read from, <root>/<name>/<sha>/<filename>. load returns nullopt if the file is
    // missing or isn't a JSON object.
    std::error_code saveJson(const std::string& name, const std::string& sha,
                             const std::filesystem::path& filename, const nlohmann::json& j);
    std::optional<nlohmann::json> loadJson(const std::string& name, const std::string& sha,
                                           const std::filesystem::path& filename);

    // A file's content, by its blob sha: <root>/<name>/blobs/<blobSha>. Shared by every
    // snapshot of the repo.
    std::error_code saveBlob(const std::string& name, const std::string& blobSha, const std::string& text);
    std::optional<std::string> loadBlob(const std::string& name, const std::string& blobSha);

    // The snapshot of name whose commit is the newest (by committer date) among those with
    // commit histories, leaving out exceptSha. nullopt if there is none.
    std::optional<RepoSnapshot> loadLatestWithCommits(const std::string& name, const std::string& exceptSha);

    // Newest snapshot by commit date containing filename, or an empty string.
    std::string latestShaWithFile(const std::string& name, const std::string& exceptSha,
                                  const std::filesystem::path& filename);

    // The files a commit changed, by its sha: <root>/<name>/commit-files/<sha>.json. Shared
    // by every snapshot of the repo. The JSON is an object.
    std::error_code saveCommitFiles(const std::string& name, const std::string& sha, const nlohmann::json& j);
    std::optional<nlohmann::json> loadCommitFiles(const std::string& name, const std::string& sha);

    // A JSON object for the whole repository, not one snapshot: <root>/<name>/<filename>.
    std::error_code saveRepoJson(const std::string& name, const std::filesystem::path& filename,
                                 const nlohmann::json& j);
    std::optional<nlohmann::json> loadRepoJson(const std::string& name, const std::filesystem::path& filename);

private:
    std::filesystem::path m_root;

    std::error_code jsonToFile(const std::filesystem::path& filepath,
                               const std::string& content);
};
extern void to_json(nlohmann::json& j, const RepoSnapshot& snap);
