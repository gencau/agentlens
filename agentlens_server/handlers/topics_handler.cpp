#include "topics_handler.h"
#include "../core/repo_tree.h"
#include "references_handler.h"

#include "../analytics/topics.h"
#include "../snapshot/store.h"
#include "../logging/logging.h"
#include "../../agentlens_core/parsers/json_parser.h"

#include <algorithm>
#include <map>
#include <vector>

using nlohmann::json;

namespace
{
    const std::filesystem::path TOPICS_FILENAME = "topics.json";
    // Version of topics.json; raise it when the results change.
    constexpr int TOPICS_VERSION = 3;
    // How many of the headings that matched no topic the reply lists, most frequent first.
    constexpr size_t MAX_UNCLASSIFIED = 40;

    // The context files written in Markdown (CLAUDE.md, AGENTS.md, copilot-instructions.md, ...):
    // symlinks are skipped, as for references.
    bool hasTopics(const ConfigFile& file)
    {
        return file.getType() == ConfigType::Context && hasReferences(file);
    }

    // For sorting the unclassified headings: the most frequent first, then by name.
    bool moreFrequent(const std::pair<std::string, int>& a, const std::pair<std::string, int>& b)
    {
        if (a.second != b.second)
            return a.second > b.second;
        return a.first < b.first;
    }
} // namespace

ApiResponse handleTopics(const std::string& repoName, const std::string& sha)
{
    JsonSnapshotStore store;
    GitHubMetadata metadata;
    std::optional<RepoSnapshot> repoSnap;
    if (auto error = loadSnapshot(repoName, sha, store, metadata, repoSnap))
        return *error;

    // Computed before for this sha, by the same rules.
    if (auto cached = loadCachedResult(store, repoName, metadata.commitSha, TOPICS_FILENAME, TOPICS_VERSION))
        return jsonResponse(200, *cached);

    json counts = json::object();   // topic -> how many files talk about it
    for (Topic topic : allTopics())
        counts[std::string(toString(topic))] = 0;

    bool failed = false;   // GitHub stopped answering: keep what we have, don't ask again
    std::map<std::string, std::string> blobShas;   // path -> blob sha, for snapshots saved without them
    bool treeFetched = false;
    std::map<std::string, int> unclassified;       // cleaned heading -> how many times it was seen
    int filesRead = 0;
    int withoutHeadings = 0;
    json files = json::array();
    for (const ConfigFile& config : repoSnap->getConfigFiles().getConfigs())
    {
        if (!hasTopics(config))
            continue;
        const std::string path = config.getPath().string();

        // Snapshots saved before blob shas were kept get theirs from the tree, fetched once.
        std::string blobSha = config.getBlobSha();
        if (blobSha.empty() && !treeFetched)
        {
            treeFetched = true;
            auto [treeResponse, treeComplete] = getRepoTree(repoName, metadata.commitSha, store);
            if (treeResponse.ok())
            {
                for (const GitHubTreeFile& file : parseFilesFromJson(treeResponse.body))
                    blobShas[file.path.string()] = file.blobSha;
            }
        }
        if (blobSha.empty())
            blobSha = blobShas[path];

        const std::optional<std::string> text = readConfigText(repoName, path, blobSha, store, failed);
        json entry;
        if (text)
        {
            const FileTopics topics = findTopics(*text);
            entry = topics;
            ++filesRead;
            if (topics.headings.empty())
                ++withoutHeadings;
            for (Topic topic : topics.topics)
            {
                const std::string name(toString(topic));
                counts[name] = counts[name].get<int>() + 1;
            }
            for (const ClassifiedHeading& classified : topics.headings)
            {
                if (classified.topics.empty())
                    ++unclassified[cleanHeading(classified.heading.text)];
            }
        }
        entry["path"] = path;
        entry["link"] = fileLink(repoName, metadata.commitSha, config.getPath());
        entry["read"] = text.has_value();
        files.push_back(entry);
    }

    // The headings no word list knows, most frequent first.
    std::vector<std::pair<std::string, int>> missed(unclassified.begin(), unclassified.end());
    std::sort(missed.begin(), missed.end(), moreFrequent);
    if (missed.size() > MAX_UNCLASSIFIED)
        missed.resize(MAX_UNCLASSIFIED);
    json unclassifiedJson = json::array();
    for (const auto& [heading, count] : missed)
        unclassifiedJson.push_back(json{{"heading", heading}, {"count", count}});

    json reply;
    reply["version"] = TOPICS_VERSION;
    reply["files"] = files;
    reply["counts"] = counts;
    reply["files_read"] = filesRead;
    reply["without_headings"] = withoutHeadings;
    reply["unclassified"] = unclassifiedJson;
    const bool complete = filesRead == static_cast<int>(files.size());
    reply["complete"] = complete;

    // Cache results only after listing the whole tree and reading every file.
    if (complete && repoSnap->getFetchComplete())
    {
        if (const std::error_code ec = store.saveJson(repoName, metadata.commitSha, TOPICS_FILENAME, reply))
            logLine("could not save topics of " + repoName + ": " + ec.message());
    }
    return jsonResponse(200, reply);
}
