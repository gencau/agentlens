#pragma once

#include "../github/commit.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

// Duplicated instructions: context files side by side that tell different agents the same
// thing, e.g. AGENTS.md, CLAUDE.md and GEMINI.md in one folder.

// identical: the copies have the same content, byte for byte (same git blob sha).
// updated together: no copy missed a change to the others since its own last change; their
// content may still differ. drifting / stale: a copy misses a few / many changes to the
// others. linked: fewer than two real copies, the others are symlinks or pointers to them.
enum class DuplicateStatus { Identical, UpdatedTogether, Drifting, Stale, Linked };

// copy: its own instructions. symlink: a link to another file. pointer: a file too small
// to hold instructions, like "@AGENTS.md" or "See AGENTS.md".
enum class DuplicateRole { Copy, Symlink, Pointer };

std::string_view toString(DuplicateStatus status);
std::string_view toString(DuplicateRole role);

struct DuplicateFile
{
    std::filesystem::path path;
    DuplicateRole role = DuplicateRole::Copy;
    std::string blobSha;       // git's id for its content; "" if unknown
    std::string target;        // a symlink's target, from the repo root ("AGENTS.md"); "" if unknown
    int behind = 0;            // commits to the other copies since this one last changed
    std::string lastChange;    // date of its newest commit; "" if unknown
};

struct DuplicateGroup
{
    std::filesystem::path folder;   // the folder they give instructions for; "" is the repository root
    std::vector<DuplicateFile> files;
    DuplicateStatus status = DuplicateStatus::UpdatedTogether;
    int behind = 0;                 // the most any copy is behind
    bool complete = true;           // false if a file's history was cut off: behind may be too low
};

// Files this small are counted as pointers, not copies.
constexpr std::uintmax_t POINTER_MAX_SIZE = 150;
// A copy this many changes behind (or more) is drifting, then stale.
constexpr int DRIFTING_FROM = 1;
constexpr int STALE_FROM = 3;

// The groups of two or more Duplicated files, by folder. Only Context files are Duplicates;
// personal files (CLAUDE.local.md) and plugin files are left out.
std::vector<DuplicateGroup> findDuplicateGroups(const ConfigFileCollection& configs,
                                          const CommitCollection& commits);

void to_json(nlohmann::json& j, const DuplicateGroup& group);
