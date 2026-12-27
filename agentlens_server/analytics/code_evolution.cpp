#include "code_evolution.h"
#include "references.h"

#include <algorithm>
#include <cctype>
#include <set>

// Files that pin dependency versions.
static const std::set<std::string> LOCKFILES = {
    "package-lock.json", "npm-shrinkwrap.json", "yarn.lock", "pnpm-lock.yaml", "bun.lock",
    "bun.lockb", "deno.lock", "Cargo.lock", "Gemfile.lock", "poetry.lock", "uv.lock",
    "Pipfile.lock", "pdm.lock", "composer.lock", "go.sum", "mix.lock", "pubspec.lock",
    "Package.resolved", "Podfile.lock", "packages.lock.json", "gradle.lockfile",
    "flake.lock", "conan.lock", "vcpkg-lock.json"
};

// Compared in lower case.
static const std::set<std::string> DOC_EXTENSIONS = {".md", ".mdx", ".markdown", ".rst", ".txt", ".adoc"};
static const std::set<std::string> DOC_FOLDERS = {"docs", "doc", "documentation"};
// Doc files usually without an extension: "LICENSE", "AUTHORS", ...
static const std::set<std::string> DOC_NAMES = {"readme", "changelog", "license", "licence",
                                                "copying", "authors", "notice", "contributors"};

static std::string lowercase(std::string text)
{
    for (char& c : text)
        // casting to unsigned char avoids utf-8 chars to be converted to a negative value.
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

// True if path is in folder or one of its subfolders. folder "" is the repository root,
// which holds every path.
static bool isUnder(const std::string& path, const std::filesystem::path& folder)
{
    if (folder.empty())
        return true;
    const std::string prefix = folder.string() + "/";
    return path.compare(0, prefix.size(), prefix) == 0;
}

std::filesystem::path scopeOf(const std::filesystem::path& configPath)
{
    std::filesystem::path scope;
    for (const auto& part : configPath.parent_path())
    {
        const std::string name = part.string();
        if (!name.empty() && name[0] == '.')
            break;
        scope /= part;
    }
    return scope;
}

ChangeKind kindOfChange(const std::filesystem::path& path)
{
    // From the path alone: plugin files aren't recognised as Config, they come out as Doc.
    if (classifyConfig(path))
        return ChangeKind::Config;

    const std::string name = path.filename().string();
    if (LOCKFILES.count(name) > 0)
        return ChangeKind::Lockfile;

    if (DOC_EXTENSIONS.count(lowercase(path.extension().string())) > 0)
        return ChangeKind::Doc;
    if (path.extension().empty() && DOC_NAMES.count(lowercase(name)) > 0)
        return ChangeKind::Doc;
    for (const auto& part : path.parent_path())
    {
        if (DOC_FOLDERS.count(lowercase(part.string())) > 0)
            return ChangeKind::Doc;
    }
    return ChangeKind::Source;
}

static std::string trimmed(const std::string& text)
{
    const size_t start = text.find_first_not_of(" \t\r");
    if (start == std::string::npos)
        return "";
    const size_t end = text.find_last_not_of(" \t\r");
    return text.substr(start, end - start + 1);
}

// True if the frontmatter (between a first line "---" and the next "---") has
// "alwaysApply: true".
static bool alwaysApplies(const std::string& text)
{
    size_t start = 0;
    bool inFrontmatter = false;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = trimmed(text.substr(start, end - start));
        start = end + 1;

        if (line == "---")
        {
            if (inFrontmatter)
                return false;   // end of the frontmatter
            inFrontmatter = true;
            continue;
        }
        if (!inFrontmatter)
            return false;   // no frontmatter: it must start on the first line
        const size_t colon = line.find(':');
        if (colon != std::string::npos && trimmed(line.substr(0, colon)) == "alwaysApply")
            return lowercase(trimmed(line.substr(colon + 1))) == "true";
    }
    return false;
}

std::vector<std::string> ruleGlobs(const std::string& text, const std::filesystem::path& configPath)
{
    std::vector<std::string> globs;
    if (alwaysApplies(text))
        return globs;

    const std::string folder = scopeOf(configPath).generic_string();
    for (const Reference& reference : findReferences(text))
    {
        if (reference.kind != ReferenceKind::Glob)
            continue;
        std::string pattern = reference.text;
        if (pattern.compare(0, 2, "./") == 0)
            pattern = pattern.substr(2);
        else if (pattern.compare(0, 1, "/") == 0)
            pattern = pattern.substr(1);
        if (!pattern.empty() && pattern.back() == '/')
            pattern += "**";   // a folder: everything in it
        if (pattern.empty())
            continue;
        if (pattern.find('/') == std::string::npos)
            pattern = "**/" + pattern;
        if (!folder.empty())
            pattern = folder + "/" + pattern;
        if (std::find(globs.begin(), globs.end(), pattern) == globs.end())
            globs.push_back(pattern);
    }
    return globs;
}

bool appliesTo(const CodeScope& scope, const std::string& path)
{
    if (!isUnder(path, scope.folder) || kindOfChange(path) != ChangeKind::Source)
        return false;
    if (scope.globs.empty())
        return true;
    for (const std::string& glob : scope.globs)
    {
        if (matchesGlob(glob, path))
            return true;
    }
    return false;
}

std::vector<std::string> sourceFilesOf(const CodeScope& scope, const std::vector<std::string>& repoFiles)
{
    std::vector<std::string> found;
    for (const std::string& file : repoFiles)
    {
        if (appliesTo(scope, file))
            found.push_back(file);
    }
    return found;
}

// For sorting scopes by folder, the root ("") first.
static bool byFolder(const CodeScope& a, const CodeScope& b)
{
    return a.folder < b.folder;
}

bool isComparedWithCode(ConfigType type)
{
    return type == ConfigType::Context || type == ConfigType::Rule;
}

std::vector<CodeScope> findCodeScopes(const ConfigFileCollection& configs,
                                      const CommitCollection& commits)
{
    const std::map<std::string, FileCommits>& history = commits.getFiles();

    std::vector<CodeScope> scopes;
    for (const ConfigFile& config : configs.getConfigs())
    {
        if (config.isSymlink() || !isComparedWithCode(config.getType()))
            continue;
        auto found = history.find(config.getPath().string());
        if (found == history.end() || found->second.commits.empty())
            continue;   // no known change to compare with

        CodeScope scope;
        scope.config = config.getPath();
        scope.folder = scopeOf(config.getPath());
        scope.lastConfigChange = found->second.commits.front().date;   // newest first
        scopes.push_back(scope);
    }

    // By folder, the root ("") first, then by path. stable_sort keeps the collection's order
    // within a folder.
    std::stable_sort(scopes.begin(), scopes.end(), byFolder);
    return scopes;
}

bool hasSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles)
{
    for (const std::string& file : repoFiles)
    {
        if (isUnder(file, folder) && kindOfChange(file) == ChangeKind::Source)
            return true;
    }
    return false;
}

std::vector<std::string> nonSourceFiles(const std::filesystem::path& folder, const std::vector<std::string>& repoFiles)
{
    std::vector<std::string> found;
    for (const std::string& file : repoFiles)
    {
        if (isUnder(file, folder) && kindOfChange(file) != ChangeKind::Source)
            found.push_back(file);
    }
    return found;
}

// One more code commit in the scope, made at date (ISO 8601).
static void addCodeCommit(CodeScope& scope, const std::string& date)
{
    ++scope.codeCommits;
    if (scope.firstCodeChange.empty() || date < scope.firstCodeChange)
        scope.firstCodeChange = date;
    if (scope.lastCodeChange.empty() || date > scope.lastCodeChange)
        scope.lastCodeChange = date;
}

void countCodeChanges(CodeScope& scope, const FileCommits& folderCommits, const CommitFiles& filesBySha,
                      const std::set<std::string>& codeWithoutFiles, bool allCodeListed)
{
    // Incomplete only if the fetched folder commits stop before this file's change.
    const bool reachesBack = !folderCommits.commits.empty() &&
                             folderCommits.commits.back().date <= scope.lastConfigChange;
    if (!folderCommits.isComplete() && !reachesBack)
    {
        scope.complete = false;
        scope.cutOff = folderCommits.status == FetchStatus::Truncated;
    }

    std::set<std::string> sourceFiles;
    bool allFilesKnown = true;
    for (const GitHubCommit& commit : folderCommits.commits)
    {
        if (commit.date <= scope.lastConfigChange)
            continue;   // the config change itself, or older

        auto found = filesBySha.find(commit.sha);
        if (found == filesBySha.end())
        {
            if (codeWithoutFiles.count(commit.sha) == 0)
            {
                if (!allCodeListed)
                    scope.complete = false;   // its files weren't fetched
                continue;
            }
            // A code change, but which source files it changed isn't known.
            allFilesKnown = false;
            addCodeCommit(scope, commit.date);
            continue;
        }

        // A code change: at least one source file the scope applies to. A commit changing
        // only docs, lockfiles, config files, other folders or files outside the globs doesn't count.
        bool changedCode = false;
        for (const std::string& file : found->second)
        {
            if (appliesTo(scope, file))
            {
                sourceFiles.insert(file);
                changedCode = true;
            }
        }
        if (!changedCode)
            continue;

        addCodeCommit(scope, commit.date);
    }
    if (allFilesKnown)
        scope.sourceFiles = static_cast<int>(sourceFiles.size());
    else
        scope.sourceFiles = std::nullopt;
}

void to_json(nlohmann::json& j, const CodeScope& scope)
{
    j = nlohmann::json{
        {"path", scope.config.string()},
        {"folder", scope.folder.string()},
        {"globs", scope.globs},
        {"last_config_change", scope.lastConfigChange},
        {"code_commits", scope.codeCommits},
        {"source_files", scope.sourceFiles ? nlohmann::json(*scope.sourceFiles) : nlohmann::json(nullptr)},
        {"cut_off", scope.cutOff},
        {"first_code_change", scope.firstCodeChange},
        {"last_code_change", scope.lastCodeChange},
        {"complete", scope.complete}
    };
}
