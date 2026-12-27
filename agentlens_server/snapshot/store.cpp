#include "store.h"
#include "repo_snapshot.h"
#include "../github/commit.h"

#include <nlohmann/json.hpp>
#include "../../utils/time_utils.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <cerrno>
#include <chrono>
#include <cstdlib>    // mkstemp
#include <filesystem>
#include <fstream>
#include <sstream>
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

    // Replaces any existing file in one step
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
    j["classification_version"] = CLASSIFICATION_VERSION;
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

std::error_code JsonSnapshotStore::saveJson(const std::string& name, const std::string& sha,
                                            const std::filesystem::path& filename, const nlohmann::json& j)
{
    std::error_code ec;
    const fs::path dir = m_root / name / sha;
    fs::create_directories(dir, ec);
    if (ec)
        return ec;
    return jsonToFile(dir / filename, j.dump());
}

std::optional<nlohmann::json> JsonSnapshotStore::loadJson(const std::string& name, const std::string& sha,
                                                          const std::filesystem::path& filename)
{
    return readJsonObject(m_root / name / sha / filename);
}

std::error_code JsonSnapshotStore::saveBlob(const std::string& name, const std::string& blobSha,
                                            const std::string& text)
{
    std::error_code ec;
    const fs::path dir = m_root / name / "blobs";
    fs::create_directories(dir, ec);
    if (ec)
        return ec;
    return jsonToFile(dir / blobSha, text);   // writes any text, not only JSON
}

std::optional<std::string> JsonSnapshotStore::loadBlob(const std::string& name, const std::string& blobSha)
{
    std::ifstream in(m_root / name / "blobs" / blobSha, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

std::optional<RepoSnapshot> JsonSnapshotStore::loadLatestWithCommits(const std::string& name,
                                                                     const std::string& exceptSha)
{
    const std::string latestSha = latestShaWithFile(name, exceptSha, COMMITS_FILENAME);
    if (latestSha.empty())
        return std::nullopt;
    return load(name, latestSha);
}

std::string JsonSnapshotStore::latestShaWithFile(const std::string& name, const std::string& exceptSha,
                                                  const fs::path& filename)
{
    std::string latestSha;
    std::chrono::system_clock::time_point latestDate;
    std::error_code ec;
    for (const fs::directory_entry& entry : fs::directory_iterator(m_root / name, ec))
    {
        const std::string sha = entry.path().filename().string();
        if (sha == exceptSha || !fs::exists(entry.path() / filename, ec))
            continue;   // also skips "blobs" and "commit-files"
        const auto snap = readConfigs(entry.path() / CONFIGS_FILENAME, name, sha);
        if (snap && (latestSha.empty() || snap->getCommitterDate() > latestDate))
        {
            latestSha = sha;
            latestDate = snap->getCommitterDate();
        }
    }
    return latestSha;
}

std::error_code JsonSnapshotStore::saveCommitFiles(const std::string& name, const std::string& sha,
                                                   const nlohmann::json& j)
{
    std::error_code ec;
    const fs::path dir = m_root / name / "commit-files";
    fs::create_directories(dir, ec);
    if (ec)
        return ec;
    return jsonToFile(dir / (sha + ".json"), j.dump());
}

std::optional<nlohmann::json> JsonSnapshotStore::loadCommitFiles(const std::string& name, const std::string& sha)
{
    return readJsonObject(m_root / name / "commit-files" / (sha + ".json"));
}

std::error_code JsonSnapshotStore::saveRepoJson(const std::string& name, const fs::path& filename,
                                                const nlohmann::json& j)
{
    std::error_code ec;
    fs::create_directories(m_root / name, ec);
    if (ec)
        return ec;
    return jsonToFile(m_root / name / filename, j.dump());
}

std::optional<nlohmann::json> JsonSnapshotStore::loadRepoJson(const std::string& name, const fs::path& filename)
{
    return readJsonObject(m_root / name / filename);
}

bool JsonSnapshotStore::isClassifiedByCurrentRules(const std::string& name, const std::string& sha)
{
    const auto j = readJsonObject(m_root / name / sha / CONFIGS_FILENAME);
    if (!j)
        return false;
    return j->value("classification_version", 1) == CLASSIFICATION_VERSION;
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
    // nullopt is written as null
    j["commits"] = snap.getCommits();
    j["config_files"] = snap.getConfigFiles().getConfigs();
}
