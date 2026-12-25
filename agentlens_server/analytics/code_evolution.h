#pragma once

#include "../github/commit.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// Do configuration files change along with the code they describe? For each config file,
// counts the code changes made in its scope (the folder it applies to) after it last changed.

// What a changed file is. Only Source counts as a code change.
enum class ChangeKind { Config, Doc, Lockfile, Source };

// The folder a config file applies to: its folder, cut at the first hidden folder
// ("packages/web/.claude/rules/x.md" -> "packages/web"). "" is the repository root.
std::filesystem::path scopeOf(const std::filesystem::path& configPath);

ChangeKind kindOfChange(const std::filesystem::path& path);

// One config file and the code it applies to.
struct CodeScope
{
    std::filesystem::path config;                // the config file
    std::filesystem::path folder;                // the folder it applies to, "" for the whole repository
    std::string lastConfigChange;                // ISO 8601: the file's newest commit
    int codeCommits = 0;                         // commits after it that changed source files here
    std::optional<int> sourceFiles = 0;          // how many different source files they changed;
                                                 // nullopt if some of those commits' files
                                                 // aren't known (see countCodeChanges)
    std::string firstCodeChange;                 // the oldest of those commits, "" if none
    std::string lastCodeChange;                  // the newest of those commits, "" if none
    bool complete = true;                        // false if some history or commit files are
                                                 // missing: there may be more code changes
    bool cutOff = false;                         // the folder had more commits since the file's
                                                 // change than are fetched: only the newest were counted
};

// One scope per config file with commits (symlinks left out), sorted by folder (the root,
// "", first), then path. Only lastConfigChange is set; countCodeChanges fills in the rest.
std::vector<CodeScope> findCodeScopes(const ConfigFileCollection& configs,
                                      const CommitCollection& commits);

// True if at least one of the repository's files is a source file in folder or below it
// (see kindOfChange).
bool hasSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles);

// The repository's files in folder or below it that are not source files: docs, lockfiles
// and config files.
std::vector<std::string> nonSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles);

// A commit's sha -> the paths of the files it changed.
using CommitFiles = std::map<std::string, std::vector<std::string>>;

// Counts the code changes in the scope from the commits that changed its folder (newest
// first), skipping those up to lastConfigChange. A later commit counts if its files
// (filesBySha) include a source file in the folder, or, when its files aren't known, if it
// is in codeWithoutFiles (then sourceFiles is nullopt). Any other commit makes the scope incomplete.
void countCodeChanges(CodeScope& scope, const FileCommits& folderCommits, const CommitFiles& filesBySha,
                      const std::set<std::string>& codeWithoutFiles = {});

void to_json(nlohmann::json& j, const CodeScope& scope);
