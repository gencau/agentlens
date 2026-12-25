#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

// References from a configuration file to the repository: the paths, imports, links and
// globs in its text, checked against the repository's files.

// Path: a file or folder named in the text ("src/api/client.ts", "docs/").
// Import: an "@path" import (CLAUDE.md, AGENTS.md). Link: a Markdown link's target.
// Glob: a pattern from the frontmatter (Cursor "globs", Claude "paths", Copilot "applyTo"):
// the files a rule applies to. Pattern: a glob written in the text ("src/**/*.test.ts").
enum class ReferenceKind { Path, Import, Link, Glob, Pattern };

// Found: it exists (a glob: it matches a file or folder). Moved: it doesn't, but one to
// three files with the same name do elsewhere. Missing: neither. NoMatch: a glob that
// matches nothing. Unknown: can't tell, e.g. outside the repository, a file git usually
// ignores (".env", "dist/"), a file name alone that is nowhere, or a Moved or Missing path
// that was never on the branch.
enum class ReferenceStatus { Found, Moved, Missing, NoMatch, Unknown };

std::string_view toString(ReferenceKind kind);
std::string_view toString(ReferenceStatus status);

struct Reference
{
    std::string text;                      // as written: "./src/api/client.ts", "**/*.{ts,tsx}"
    ReferenceKind kind = ReferenceKind::Path;
    int line = 0;                          // where, from 1
};

// The references in a Markdown configuration file, each once (at its first line).
// Fenced code blocks are skipped.
std::vector<Reference> findReferences(const std::string& text);

// True if path matches the glob pattern: "*" matches within one folder name, "**" any
// number of folders, "?" one character, "{ts,tsx}" either word.
bool matchesGlob(const std::string& pattern, const std::string& path);

// The repository's files, with every folder that holds one, for quick lookups.
struct RepoTree
{
    std::set<std::string> files;
    std::set<std::string> folders;
    std::map<std::string, std::vector<std::string>> byName;   // "client.ts" -> its paths

    explicit RepoTree(const std::vector<std::string>& paths);
};

// When and how a missing or moved reference stopped working: the last commit that
// changed the path it named.
struct Breakage
{
    std::string path;        // the repo path that commit removed or renamed
    std::string sha;
    std::string date;        // ISO 8601
    std::string renamedTo;   // "" if the file was deleted
};

struct CheckedReference
{
    Reference reference;
    ReferenceStatus status = ReferenceStatus::Unknown;
    std::string found;                     // Found: the repo path it names (a glob: a match)
    std::vector<std::string> lookedFor;    // Moved/Missing: the repo paths it could name
    std::vector<std::string> movedTo;      // Moved: the files with the same name (1 to 3)
    std::optional<Breakage> breakage;      // Moved/Missing: filled from the history, if known
    bool historyChecked = false;           // true once the history was searched (a path
                                           // never on the branch is then Unknown)
};

// Checks one reference from the configuration file at configPath. A relative path is tried
// from the file's folder, from the folder it applies to (see scopeOf), then from the root.
// A path that ends a repo path is found too: "vs/base/common/actions.ts" is written from
// "src/" for "src/vs/base/common/actions.ts".
CheckedReference checkReference(const Reference& reference, const std::filesystem::path& configPath,
                                const RepoTree& tree);

void to_json(nlohmann::json& j, const CheckedReference& checked);
