#include "store.h"
#include "repo_snapshot.h"
#include "../github/commit.h"

#include <nlohmann/json.hpp>
#include "../../utils/time_utils.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <cerrno>
#include <cstdlib>    // mkstemp
#include <filesystem>
#include <fstream>
#include <unistd.h>   // close

namespace
{
    namespace fs = std::filesystem;

    const fs::path CONFIGS_FILENAME = "configs.json";
    const fs::path COMMITS_FILENAME = "commits.json";
    const fs::path TEMP_SYNC_FOLDER = ".tmp";

    // Parses a JSON file whose top level is an object.
    // nullopt if the file can't be opened, isn't valid JSON, or isn't an object.
    std::optional<nlohmann::json> readJsonObject(const fs::path& path)
    {
        std::ifstream in(path);
        if (!in)
            return std::nullopt;

        nlohmann::json j = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false);
        if (!j.is_object())   // also catches a failed parse (is_discarded)
            return std::nullopt;
        return j;
    }

    // Read configs.json. A repo snapshot with dates and config files.
    std::optional<RepoSnapshot> readConfigs(const fs::path& path, const std::string& name, const std::string& sha)
    {
        const auto j = readJsonObject(path);
        if (!j)
            return std::nullopt;

        const auto fetched = fromIsoUtc(j->value("fetch_date", ""));
        const auto committerDate = fromIsoUtc(j->value("committer_date", ""));
        if (!fetched || !committerDate)
            return std::nullopt;

        auto configFiles = from_json(j->value("configs", nlohmann::json()));
        if (!configFiles)
            return std::nullopt;

        auto complete = j->value("fetch_complete", false);

        RepoSnapshot snap(name, sha, *fetched, *committerDate, 
                          complete);
        snap.setConfigFileCollection(std::move(*configFiles));
        return snap;
    }

    // Read commits.json. Return nullopt if the file is malformed, or if its
    // dates don't match the snapshot.
    std::optional<CommitCollection> readCommits(const fs::path& path, const RepoSnapshot& snap)
    {
        const auto j = readJsonObject(path);
        if (!j)
            return std::nullopt;

        // Require the committer dates to match
        if (fromIsoUtc(j->value("committer_date", "")) != snap.getCommitterDate())
            return std::nullopt;

        const auto files = j->find("files");
        if (files == j->end())
            return std::nullopt;

        return CommitCollection::from_json(*files);
    }
}

JsonSnapshotStore::JsonSnapshotStore(std::filesystem::path root) :
    m_root(std::move(root))
{}

std::error_code JsonSnapshotStore::jsonToFile(const std::filesystem::path& filepath,
                                              const std::string& contents)
{
    std::error_code ec;
    const fs::path tempDir = m_root / TEMP_SYNC_FOLDER;
    fs::create_directories(tempDir, ec);
    if (ec)
        return ec;

    std::string tempName = (tempDir / "snapshot-XXXXXX").string();
    const int fd = ::mkstemp(tempName.data());
    if (fd == -1)
        return {errno, std::generic_category()};
    ::close(fd);

    const fs::path tempPath = tempName;

    std::ofstream file(tempPath, std::ios::binary | std::ios::trunc);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.close();

    if (!file) 
    {
        fs::remove(tempPath, ec);
        return std::make_error_code(std::errc::io_error);
    }

    // Replaces any existing file in one step: avoids write sync issues
    std::error_code ec_remove;
    fs::rename(tempPath, filepath, ec);
    if (ec)
        fs::remove(tempPath, ec_remove);
    return ec;
}

std::error_code JsonSnapshotStore::saveConfigs(const RepoSnapshot& snap)
{
    std::error_code ec;
    std::filesystem::path dir(m_root / snap.getName() / snap.getSha());
    std::filesystem::create_directories(dir, ec);
    if (ec)
        return ec;

    nlohmann::json j;
    j["fetch_date"] = toIsoUtc(snap.getFetchDate());
    j["committer_date"] = toIsoUtc(snap.getCommitterDate());
    j["fetch_complete"] = snap.getFetchComplete();
    j["configs"] = nlohmann::json(snap.getConfigFiles().getConfigs());
    const std::string contents = j.dump();
    
    return jsonToFile(dir / CONFIGS_FILENAME, contents);
}

std::error_code JsonSnapshotStore::saveCommits(const RepoSnapshot& snap)
{
    std::error_code ec;
    std::filesystem::path dir(m_root / snap.getName() / snap.getSha());
    std::filesystem::create_directories(dir, ec);
    if (ec)
        return ec;

    nlohmann::json j;
    j["fetch_date"] = toIsoUtc(snap.getFetchDate());
    j["committer_date"] = toIsoUtc(snap.getCommitterDate());
    j["files"] = snap.getCommits();   // each file has its own "complete" flag

    const std::string contents = j.dump();
    
    return jsonToFile(dir / COMMITS_FILENAME, contents);
}

std::optional<RepoSnapshot> JsonSnapshotStore::load(const std::string& name, const std::string& sha)
{
    const fs::path dir = m_root / name / sha;

    auto snap = readConfigs(dir / CONFIGS_FILENAME, name, sha);
    if (!snap)
        return std::nullopt;

    // commits.json only exists once commits have been fetched for this snapshot.
    const fs::path commitsPath = dir / COMMITS_FILENAME;
    std::error_code ec;
    if (!fs::exists(commitsPath, ec))
        return snap;

    auto commits = readCommits(commitsPath, *snap);
    if (commits.has_value())
        snap->setCommits(std::move(*commits));
    // No commits: may still be a valid snapshot, but no commits fetched yet
    return snap;
}

void to_json(nlohmann::json& j, const RepoSnapshot& snap)
{
    j["name"] = snap.getName();
    j["sha"] = snap.getSha();
    j["fetch_date"] = toIsoUtc(snap.getFetchDate());
    j["committer_date"] = toIsoUtc(snap.getCommitterDate());
    j["fetch_complete"] = snap.getFetchComplete();
    // This 'magically' works
    j["commits"] = snap.getCommits();
    j["config_files"] = snap.getConfigFiles().getConfigs();
}
