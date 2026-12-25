#include "introductions.h"

#include <algorithm>
#include <map>

// For sorting: the older introduction comes first.
static bool olderFirst(const TypeIntroduction& a, const TypeIntroduction& b)
{
    return a.date < b.date;
}

std::vector<TypeIntroduction> findTypeIntroductions(const ConfigFileCollection& configs,
                                                    const CommitCollection& commits)
{
    const std::map<std::string, FileCommits>& history = commits.getFiles();

    // The oldest commit so far for each type, in ConfigType order.
    std::map<ConfigType, TypeIntroduction> byType;
    for (const ConfigFile& config : configs.getConfigs())
    {
        TypeIntroduction& introduction = byType[config.getType()];
        introduction.type = config.getType();

        auto found = history.find(config.getPath().string());
        if (found == history.end())
        {
            introduction.complete = false;   // not fetched
            continue;
        }
        const FileCommits& file = found->second;
        if (!file.isComplete())
            introduction.complete = false;   // older commits may be missing
        if (file.commits.empty())
            continue;

        // Commits are newest first, so the last one is the oldest we have.
        const GitHubCommit& oldest = file.commits.back();
        if (introduction.date.empty() || oldest.date < introduction.date)
        {
            introduction.path = config.getPath();
            introduction.sha = oldest.sha;
            introduction.date = oldest.date;
        }
    }

    std::vector<TypeIntroduction> introductions;
    for (const auto& [type, introduction] : byType)
    {
        if (!introduction.date.empty())   // no commits found for any of its files
            introductions.push_back(introduction);
    }

    // Oldest first; types with the same date stay in ConfigType order.
    std::stable_sort(introductions.begin(), introductions.end(), olderFirst);
    return introductions;
}

void to_json(nlohmann::json& j, const TypeIntroduction& introduction)
{
    j = nlohmann::json{
        {"type", std::string(toString(introduction.type))},
        {"path", introduction.path.string()},
        {"sha", introduction.sha},
        {"date", introduction.date},
        {"complete", introduction.complete}
    };
}
