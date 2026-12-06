#include "writer.h"
#include "repo_snapshot.h"
#include "../github/commit.h"

#include <nlohmann/json.hpp>
#include "../../utils/time_utils.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <cerrno>
#include <fstream>

JsonSnapshotWriter::JsonSnapshotWriter(const std::string& id) :
    SnapshotWriter(id)
{}

std::error_code JsonSnapshotWriter::write(const RepoSnapshot& snap)
{
    std::ofstream file(m_id, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        return {errno ? errno : EIO, std::generic_category()};
    }

    const std::string contents = nlohmann::json(snap).dump();
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.close();

    if (!file) {
        return {errno ? errno : EIO, std::generic_category()};
    }

    return {};
}

void to_json(nlohmann::json& j, const RepoSnapshot& snap)
{
    j["name"] = snap.getName();
    j["sha"] = snap.getSha();
    j["fetch_date"] = toIsoUtc(snap.getFetchDate());
    j["committer_date"] = toIsoUtc(snap.getCommitterDate());
    // This 'magically' works
    j["commits"] = snap.getCommits();
    j["config_files"] = snap.getConfigFiles().getConfigs();
}
