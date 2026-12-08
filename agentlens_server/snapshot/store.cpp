#include "store.h"
#include "repo_snapshot.h"
#include "../github/commit.h"

#include <nlohmann/json.hpp>
#include "../../utils/time_utils.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <cerrno>
#include <filesystem>
#include <fstream>

namespace
{
    namespace fs = std::filesystem;

    const fs::path CONFIGS_FILENAME = "configs.json";
    const fs::path COMMITS_FILENAME = "commits.json";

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

        RepoSnapshot snap(name, sha, *fetched, *committerDate);
        snap.setConfigFileCollection(std::move(*configFiles));
        return snap;
    }

    // Read commits.json. Return nullopt if the file is malformed, or if its
    // dates don't match the snapshot.
    std::optional<std::vector<GitHubCommit>> readCommits(const fs::path& path, const RepoSnapshot& snap)
    {
        const auto j = readJsonObject(path);
        if (!j)
            return std::nullopt;

        if (fromIsoUtc(j->value("fetch_date", "")) != snap.getFetchDate() ||
            fromIsoUtc(j->value("committer_date", "")) != snap.getCommitterDate())
            return std::nullopt;

        const auto array = j->find("commits");
        if (array == j->end() || !array->is_array())
            return std::nullopt;

        std::vector<GitHubCommit> commits;
        for (const auto& entry : *array)
        {
            auto commit = GitHubCommit::from_json(entry);
            if (!commit)
                return std::nullopt;
            commits.push_back(std::move(*commit));
        }
        return commits;
    }
}

JsonSnapshotStore::JsonSnapshotStore(std::filesystem::path root) :
    m_root(std::move(root))
{}

std::error_code JsonSnapshotStore::jsonToFile(const std::string& filepath,
                                              const std::string& contents)
{
    std::ofstream file(filepath);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.close();

    if (!file) 
    {
        return {errno ? errno : EIO, std::generic_category()};
    }

    return {};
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
    j["commits"] = snap.getCommits();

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
    if (!commits)
        return std::nullopt;

    snap->setCommits(std::move(*commits));
    return snap;
}

void to_json(nlohmann::json& j, const RepoSnapshot& snap)
{
    j["name"] = snap.getName();
    j["sha"] = snap.getSha();
    j["fetch_date"] = toIsoUtc(snap.getFetchDate());
    // This 'magically' works
    j["commits"] = snap.getCommits();
    j["config_files"] = snap.getConfigFiles().getConfigs();
}
