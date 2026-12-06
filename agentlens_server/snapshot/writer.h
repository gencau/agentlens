#pragma once
#include <string>
#include <system_error>
#include <nlohmann/json_fwd.hpp>

class RepoSnapshot;

class SnapshotWriter
{
public:
    explicit SnapshotWriter(const std::string& id) : m_id(id) {}
    virtual std::error_code write(const RepoSnapshot& snap) = 0;

protected:
    std::string m_id;
};

class JsonSnapshotWriter : public SnapshotWriter
{
public:
    JsonSnapshotWriter(const std::string& id);
    std::error_code write(const RepoSnapshot& snap) override;
};
extern void to_json(nlohmann::json& j, const RepoSnapshot& snap);
