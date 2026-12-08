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

private:
    std::filesystem::path m_root;

    std::error_code jsonToFile(const std::filesystem::path& filepath,
                               const std::string& content);
};
extern void to_json(nlohmann::json& j, const RepoSnapshot& snap);
