#pragma once

#include "../github/commit.h"
#include "../../agentlens_core/agent_configs/config_files.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// Do configuration files change along with the code they describe? For each config file,
// counts the code changes made in its scope (the folder it applies to, narrowed by a rule's
// globs) after it last changed.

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
    std::vector<std::string> globs;              // a rule's globs, from the repository root
                                                 // ("packages/web/src/**/*.ts"); empty: the whole folder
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
    std::string windowStart;                    // set when the last edit predates the window

    const std::string& since() const
    {
        return windowStart.empty() ? lastConfigChange : windowStart;
    }
};

// True for the config types compared with the code: the ones agents load on their own while
// working on it (Context and Rule). Commands, subagents, skills, hooks, settings, MCP and
// plugin files are used on demand or configure the agent itself.
bool isComparedWithCode(ConfigType type);

// One scope per context file or rule with commits (symlinks left out), sorted by folder (the
// root, "", first), then path. The snapshot date bounds how far back each count goes.
std::vector<CodeScope> findCodeScopes(const ConfigFileCollection& configs,
                                      const CommitCollection& commits,
                                      std::chrono::system_clock::time_point snapshotDate);

// A rule's frontmatter globs (Cursor "globs", Claude "paths", Copilot "applyTo"), written
// from the folder it applies to and returned from the repository root. A pattern without "/"
// matches names at any depth. Empty if there are none, or if a Cursor rule has
// "alwaysApply: true".
// ("packages/web/.cursor/rules/ui.mdc", "globs: src/**/*.tsx, *.css")
//     -> {"packages/web/src/**/*.tsx", "packages/web/**/*.css"}
std::vector<std::string> ruleGlobs(const std::string& text, const std::filesystem::path& configPath);

// True if path is a source file the scope applies to: in its folder and, if it has globs,
// matching one of them.
bool appliesTo(const CodeScope& scope, const std::string& path);

// The repository's source files the scope applies to (see appliesTo).
std::vector<std::string> sourceFilesOf(const CodeScope& scope, const std::vector<std::string>& repoFiles);

// True if at least one of the repository's files is a source file in folder or below it
// (see kindOfChange).
bool hasSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles);

// The repository's files in folder or below it that are not source files: docs, lockfiles
// and config files.
std::vector<std::string> nonSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles);

// A commit's sha -> the paths of the files it changed.
using CommitFiles = std::map<std::string, std::vector<std::string>>;

// Counts the code changes in the scope from the commits that changed its folder (newest
// first), skipping those up to scope.since(). A later commit counts if its files
// (filesBySha) include a source file the scope applies to, or, when its files aren't known,
// if it is in codeWithoutFiles (then sourceFiles is nullopt). Any other commit whose files
// aren't known makes the scope incomplete, unless allCodeListed says codeWithoutFiles holds
// every code change among them: then it doesn't count.
void countCodeChanges(CodeScope& scope, const FileCommits& folderCommits, const CommitFiles& filesBySha,
                      const std::set<std::string>& codeWithoutFiles = {}, bool allCodeListed = false);

void to_json(nlohmann::json& j, const CodeScope& scope);
