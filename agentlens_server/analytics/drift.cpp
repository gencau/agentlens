#include "drift.h"

#include <map>
#include <optional>
#include <set>

std::string_view toString(DuplicateStatus status)
{
    switch (status)
    {
        case DuplicateStatus::Identical:       return "identical";
        case DuplicateStatus::UpdatedTogether: return "updated_together";
        case DuplicateStatus::Drifting:        return "drifting";
        case DuplicateStatus::Stale:           return "stale";
        case DuplicateStatus::Linked:          return "linked";
    }
    return "unknown";
}

std::string_view toString(DuplicateRole role)
{
    switch (role)
    {
        case DuplicateRole::Copy:    return "copy";
        case DuplicateRole::Symlink: return "symlink";
        case DuplicateRole::Pointer: return "pointer";
    }
    return "unknown";
}

// The folder a Duplicated file gives instructions for, or nullopt if it isn't one.
// "packages/web/.claude/CLAUDE.md" and ".github/copilot-instructions.md" apply to the
// folder holding .claude or .github.
static std::optional<std::filesystem::path> duplicateFolder(const ConfigFile& file)
{
    if (file.getType() != ConfigType::Context)
        return std::nullopt;

    const std::string name = file.getFilename();
    const std::filesystem::path folder = file.getPath().parent_path();

    if (name == "AGENTS.md" || name == "GEMINI.md" || name == ".cursorrules")
        return folder;
    if (name == "CLAUDE.md")
    {
        if (folder.filename() == ".claude")
            return folder.parent_path();
        return folder;
    }
    if (name == "copilot-instructions.md" && folder.filename() == ".github")
        return folder.parent_path();
    return std::nullopt;
}

// Where a symlink points, from the repo root: "docs/CLAUDE.md" -> "../AGENTS.md" is
// "AGENTS.md". A target outside the repo (or an absolute one) is kept as written.
static std::string symlinkTargetFromRoot(const ConfigFile& file)
{
    const std::filesystem::path written = file.getSymlinkTarget();
    if (written.empty() || written.is_absolute())
        return written.string();

    const std::filesystem::path fromRoot = (file.getPath().parent_path() / written).lexically_normal();
    if (fromRoot.empty() || *fromRoot.begin() == "..")
        return written.string();
    return fromRoot.string();
}

static DuplicateRole roleOf(const ConfigFile& file)
{
    if (file.isSymlink())
        return DuplicateRole::Symlink;
    if (file.getSize() <= POINTER_MAX_SIZE)
        return DuplicateRole::Pointer;
    return DuplicateRole::Copy;
}

// True if there are two or more real copies and they all have the same, known content.
static bool copiesAreIdentical(const DuplicateGroup& group)
{
    std::string firstSha;
    int copies = 0;
    for (const DuplicateFile& file : group.files)
    {
        if (file.role != DuplicateRole::Copy)
            continue;
        if (file.blobSha.empty())
            return false;   // unknown content: can't tell
        if (copies == 0)
            firstSha = file.blobSha;
        else if (file.blobSha != firstSha)
            return false;
        ++copies;
    }
    return copies >= 2;
}

// Fills in the files' lastChange and behind, then the group's status and behind.
static void measureDrift(DuplicateGroup& group, const CommitCollection& commits)
{
    const std::map<std::string, FileCommits>& history = commits.getFiles();

    // The copies we can compare: real files whose history we have (pointers into group.files).
    std::vector<DuplicateFile*> copies;
    for (DuplicateFile& file : group.files)
    {
        auto found = history.find(file.path.string());
        if (found == history.end())
        {
            group.complete = false;   // not fetched
            continue;
        }
        if (!found->second.isComplete())
            group.complete = false;
        if (found->second.commits.empty())
            continue;

        // Commits are newest first, so the first one is the last change.
        file.lastChange = found->second.commits.front().date;
        if (file.role == DuplicateRole::Copy)
            copies.push_back(&file);
    }

    // Identical copies: the history doesn't matter.
    if (copiesAreIdentical(group))
    {
        group.status = DuplicateStatus::Identical;
        return;
    }

    if (copies.size() < 2)
    {
        group.status = DuplicateStatus::Linked;
        return;
    }

    for (DuplicateFile* copy : copies)
    {
        // Every commit that changed another copy after this copy's last change, each once.
        std::set<std::string> missed;
        for (const DuplicateFile* other : copies)
        {
            if (other == copy)
                continue;
            for (const GitHubCommit& commit : history.at(other->path.string()).commits)
            {
                if (commit.date > copy->lastChange)
                    missed.insert(commit.sha);
            }
        }
        copy->behind = static_cast<int>(missed.size());
        if (copy->behind > group.behind)
            group.behind = copy->behind;
    }

    if (group.behind >= STALE_FROM)
        group.status = DuplicateStatus::Stale;
    else if (group.behind >= DRIFTING_FROM)
        group.status = DuplicateStatus::Drifting;
    else
        group.status = DuplicateStatus::UpdatedTogether;
}

std::vector<DuplicateGroup> findDuplicateGroups(const ConfigFileCollection& configs,
                                          const CommitCollection& commits)
{
    // The Duplicateed files of each folder, sorted by folder, the root ("") first.
    std::map<std::filesystem::path, DuplicateGroup> byFolder;
    for (const ConfigFile& config : configs.getConfigs())
    {
        std::optional<std::filesystem::path> folder = duplicateFolder(config);
        if (!folder)
            continue;

        DuplicateGroup& group = byFolder[*folder];
        group.folder = *folder;
        DuplicateFile file;
        file.path = config.getPath();
        file.role = roleOf(config);
        file.blobSha = config.getBlobSha();
        if (file.role == DuplicateRole::Symlink)
            file.target = symlinkTargetFromRoot(config);
        group.files.push_back(file);
    }

    std::vector<DuplicateGroup> groups;
    for (auto& [folder, group] : byFolder)
    {
        if (group.files.size() < 2)
            continue;   // nothing to Duplicate
        measureDrift(group, commits);
        groups.push_back(group);
    }
    return groups;
}

void to_json(nlohmann::json& j, const DuplicateGroup& group)
{
    nlohmann::json files = nlohmann::json::array();
    for (const DuplicateFile& file : group.files)
    {
        nlohmann::json entry = {
            {"path", file.path.string()},
            {"role", std::string(toString(file.role))},
            {"behind", file.behind},
            {"last_change", file.lastChange}
        };
        if (file.role == DuplicateRole::Symlink)
            entry["target"] = file.target;
        files.push_back(entry);
    }

    j = nlohmann::json{
        {"folder", group.folder.string()},
        {"status", std::string(toString(group.status))},
        {"behind", group.behind},
        {"complete", group.complete},
        {"files", files}
    };
}
