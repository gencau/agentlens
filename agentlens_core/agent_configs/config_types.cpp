#include <algorithm>
#include <string>

#include "config_types.h"

// Agent configuration paths for Claude Code, Codex, Gemini CLI and GitHub Copilot,
// from each agent's documentation (December 2026). We only see a repository's paths,
// not file contents, so some configuration can't be told apart:
// - Claude and Gemini hooks live inside their settings.json, and Codex and Gemini MCP
//   servers inside their settings file: those files count as Settings.
// - Codex .codex/rules/*.rules and Gemini .gemini/policies/*.toml are command
//   permission policies, not instructions, so they count as Settings, not Rule.
// - Files inside a plugin (Claude Code, Codex, Copilot) or a Gemini CLI extension count
//   as Plugin, whatever they are: they are packaged to be installed in other projects.
//   The agents read each other's plugin formats, so the formats are not told apart.

// A file with one of these names is configuration wherever it is in the repository.
struct NameRule
{
    std::string_view fileName;
    ConfigType type;
};

constexpr NameRule nameRules[] = {
    {"AGENTS.md",          ConfigType::Context},   // Codex, Copilot, Claude, Gemini (if configured)
    {"AGENTS.override.md", ConfigType::Context},   // Codex: read instead of AGENTS.md
    {"CLAUDE.md",          ConfigType::Context},   // Claude
    {"CLAUDE.local.md",    ConfigType::Context},   // Claude: personal, usually not committed
    {"GEMINI.md",          ConfigType::Context},   // Gemini
    {".mcp.json",          ConfigType::MCP},       // Claude (repository root), Copilot CLI
    {"gemini-extension.json", ConfigType::Plugin}, // Gemini: an extension's manifest
};

// A file inside a folder. The folder can itself be anywhere in the repository (so
// "packages/web/.claude/agents" matches ".claude/agents"), since the agents also read
// configuration from subfolders of a project.
struct FolderRule
{
    std::string_view folder;     // one or more folders, e.g. ".claude/agents"
    std::string_view fileName;   // the exact file name, or "" to match on suffix instead
    std::string_view suffix;     // the end of the file name, e.g. ".md"; used when fileName is ""
                                 // (both "" matches every file in the folder)
    bool subfolders;             // true: files in subfolders of folder count too
    ConfigType type;
};

constexpr FolderRule folderRules[] = {
    // Context
    {".github",              "copilot-instructions.md", "",                 false, ConfigType::Context},   // Copilot

    // Commands
    {".claude/commands",     "",                        ".md",              true,  ConfigType::Command},   // Claude, Copilot CLI
    {".gemini/commands",     "",                        ".toml",            true,  ConfigType::Command},   // Gemini
    {".github/prompts",      "",                        ".prompt.md",       false, ConfigType::Command},   // Copilot in VS Code

    // Subagents
    {".claude/agents",       "",                        ".md",              true,  ConfigType::Subagent},  // Claude, Copilot CLI
    {".codex/agents",        "",                        ".toml",            true,  ConfigType::Subagent},  // Codex
    {".gemini/agents",       "",                        ".md",              false, ConfigType::Subagent},  // Gemini
    {".github/agents",       "",                        ".md",              false, ConfigType::Subagent},  // Copilot (*.agent.md or *.md)
    {".github/chatmodes",    "",                        ".chatmode.md",     false, ConfigType::Subagent},  // Copilot, older name

    // Skills: one folder per skill, with a SKILL.md in it
    {".claude/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill},     // Claude, Copilot
    {".agents/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill},     // Codex, Gemini, Copilot
    {".codex/skills",        "SKILL.md",                "",                 true,  ConfigType::Skill},     // Codex
    {".gemini/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill},     // Gemini
    {".github/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill},     // Copilot
    {".cursor/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill},     // Cursor

    // Settings
    {".claude",              "settings.json",           "",                 false, ConfigType::Settings},  // Claude (also holds hooks)
    {".claude",              "settings.local.json",     "",                 false, ConfigType::Settings},  // Claude, personal
    {".codex",               "config.toml",             "",                 false, ConfigType::Settings},  // Codex (also MCP, hooks)
    {".gemini",              "settings.json",           "",                 false, ConfigType::Settings},  // Gemini (also MCP, hooks)
    {".github/copilot",      "settings.json",           "",                 false, ConfigType::Settings},  // Copilot CLI
    {".github/copilot",      "settings.local.json",     "",                 false, ConfigType::Settings},  // Copilot CLI, personal
    {".github/workflows",    "copilot-setup-steps.yml", "",                 false, ConfigType::Settings},  // Copilot cloud agent
    {".codex/rules",         "",                        ".rules",           false, ConfigType::Settings},  // Codex command permissions
    {".gemini/policies",     "",                        ".toml",            false, ConfigType::Settings},  // Gemini command permissions

    // Hooks
    {".codex",               "hooks.json",              "",                 false, ConfigType::Hook},      // Codex
    {".github/hooks",        "",                        ".json",            false, ConfigType::Hook},      // Copilot

    // Rules: instructions that only apply to some files
    {".claude/rules",        "",                        ".md",              true,  ConfigType::Rule},      // Claude, Copilot CLI
    {".github/instructions", "",                        ".instructions.md", true,  ConfigType::Rule},      // Copilot

    // MCP servers
    {".github",              "mcp.json",                "",                 false, ConfigType::MCP},       // Copilot CLI
    {".vscode",              "mcp.json",                "",                 false, ConfigType::MCP},       // Copilot in VS Code

    // Plugins: the manifests (see manifestFolders) and marketplaces, which list plugins.
    // A plugin's other files are in pluginRules below.
    {".claude-plugin",       "plugin.json",             "",                 false, ConfigType::Plugin},    // Claude, Codex, Copilot
    {".codex-plugin",        "plugin.json",             "",                 false, ConfigType::Plugin},    // Codex
    {".cursor-plugin",       "plugin.json",             "",                 false, ConfigType::Plugin},    // Cursor, Codex
    {".plugin",              "plugin.json",             "",                 false, ConfigType::Plugin},    // Copilot (older format)
    {".github/plugin",       "plugin.json",             "",                 false, ConfigType::Plugin},    // Copilot
    {".claude-plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin},    // Claude, Codex, Copilot
    {".cursor-plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin},    // Cursor, Codex
    {".plugin",              "marketplace.json",        "",                 false, ConfigType::Plugin},    // Copilot
    {".github/plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin},    // Copilot
    {".agents/plugins",      "marketplace.json",        "",                 false, ConfigType::Plugin},    // Codex
    {".agents/plugins",      "api_marketplace.json",    "",                 false, ConfigType::Plugin},    // Codex
};

// The folders a plugin's manifest (plugin.json) can be in, relative to the plugin's
// folder: "my-plugin/.codex-plugin/plugin.json" is a plugin in "my-plugin".
constexpr std::string_view manifestFolders[] = {
    ".claude-plugin",   // Claude; Codex and Copilot read it too
    ".codex-plugin",    // Codex
    ".cursor-plugin",   // Cursor; Codex reads it too
    ".plugin",          // Copilot (older format)
    ".github/plugin",   // Copilot
};

// The files of a plugin or extension. Here the folder is relative to the plugin's own
// folder and must be at the top: for a plugin in "my-plugin", "commands" matches
// "my-plugin/commands/review.md" but not "my-plugin/docs/commands/review.md".
// "" is the plugin's folder.
constexpr FolderRule pluginRules[] = {
    {"commands",             "",                        ".md",              true,  ConfigType::Plugin},    // Claude
    {"commands",             "",                        ".toml",            true,  ConfigType::Plugin},    // Gemini
    {"agents",               "",                        ".md",              true,  ConfigType::Plugin},    // Claude
    {"skills",               "SKILL.md",                "",                 true,  ConfigType::Plugin},    // Claude, Gemini
    {"hooks",                "hooks.json",              "",                 false, ConfigType::Plugin},    // Claude, Gemini
    {"",                     "hooks.json",              "",                 false, ConfigType::Plugin},    // Copilot
    {"",                     ".mcp.json",               "",                 false, ConfigType::Plugin},    // Claude, Codex, Copilot
    {"",                     "mcp.json",                "",                 false, ConfigType::Plugin},    // Agent Plugins format
    {".github",              "mcp.json",                "",                 false, ConfigType::Plugin},    // Copilot
    {"",                     "lsp.json",                "",                 false, ConfigType::Plugin},    // Copilot: language servers
    {".github",              "lsp.json",                "",                 false, ConfigType::Plugin},    // Copilot: language servers
    {"",                     ".app.json",               "",                 false, ConfigType::Plugin},    // Codex: apps
    {"",                     "SKILL.md",                "",                 false, ConfigType::Plugin},    // Copilot: a plugin that is one skill
    {"",                     "GEMINI.md",               "",                 false, ConfigType::Plugin},    // Gemini
    {"",                     "plugin.json",             "",                 false, ConfigType::Plugin},    // Agent Plugins format: the manifest
    {"com.github.copilot",   "",                        "",                 true,  ConfigType::Plugin},    // Agent Plugins format, Copilot part: every file
};

static bool endsWith(const std::string& text, std::string_view suffix)
{
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static bool matchesFileName(const std::string& fileName, const FolderRule& rule)
{
    if (!rule.fileName.empty())
        return fileName == rule.fileName;
    return endsWith(fileName, rule.suffix);
}

// True if the folders are found in folders at position start. Without
// subfolders, they must also be the last and contain the file.
static bool foldersMatchAt(const std::vector<std::filesystem::path>& folders,
                           const std::vector<std::filesystem::path>& wanted,
                           size_t start, bool subfolders)
{
    if (start + wanted.size() > folders.size())
        return false;
    if (!std::equal(wanted.begin(), wanted.end(), folders.begin() + start))
        return false;

    const bool directlyInside = (start + wanted.size() == folders.size());
    return directlyInside || subfolders;
}

// True if the file is in rule.folder, e.g. "src/.claude/agents/review.md" is in
// ".claude/agents". With rule.subfolders, it can also be deeper below it.
static bool isInFolder(const std::filesystem::path& path, const FolderRule& rule)
{
    // The folders the file is in, e.g. {"src", ".claude", "agents"}, and the ones the rule asks for.
    const std::filesystem::path parent = path.parent_path();
    const std::vector<std::filesystem::path> folders(parent.begin(), parent.end());
    const std::filesystem::path ruleFolder(rule.folder);
    const std::vector<std::filesystem::path> wanted(ruleFolder.begin(), ruleFolder.end());

    // Try each place where the wanted folders could start.
    for (size_t start = 0; start + wanted.size() <= folders.size(); ++start)
    {
        if (foldersMatchAt(folders, wanted, start, rule.subfolders))
            return true;
    }
    return false;
}

// True if the file is in pluginRoot/rule.folder, e.g. "plugins/legal/agents/review.md"
// is in "plugins/legal" + "agents". Unlike isInFolder, the match must start at the
// repository root.
static bool isInPluginFolder(const std::filesystem::path& path,
                             const std::filesystem::path& pluginRoot,
                             const FolderRule& rule)
{
    const std::filesystem::path parent = path.parent_path();
    const std::vector<std::filesystem::path> folders(parent.begin(), parent.end());

    // The plugin's folders followed by the rule's, e.g. {"plugins", "legal", "agents"}.
    std::vector<std::filesystem::path> wanted(pluginRoot.begin(), pluginRoot.end());
    const std::filesystem::path ruleFolder(rule.folder);
    wanted.insert(wanted.end(), ruleFolder.begin(), ruleFolder.end());

    return foldersMatchAt(folders, wanted, 0, rule.subfolders);
}

// True if the file is one of the plugin's own files (pluginRules), for a plugin in pluginRoot.
static bool isPluginFile(const std::filesystem::path& path, const std::filesystem::path& pluginRoot)
{
    const std::string fileName = path.filename().string();
    for (const FolderRule& rule : pluginRules)
    {
        if (matchesFileName(fileName, rule) && isInPluginFolder(path, pluginRoot, rule))
            return true;
    }
    return false;
}

// For a plugin.json in one of manifestFolders, the plugin's folder:
// "plugins/legal/.github/plugin/plugin.json" gives "plugins/legal".
static std::optional<std::filesystem::path> pluginRootOfManifest(const std::filesystem::path& path)
{
    if (path.filename() != "plugin.json")
        return std::nullopt;

    const std::filesystem::path parent = path.parent_path();
    const std::vector<std::filesystem::path> folders(parent.begin(), parent.end());
    for (std::string_view manifestFolder : manifestFolders)
    {
        const std::filesystem::path manifestPath(manifestFolder);
        const std::vector<std::filesystem::path> wanted(manifestPath.begin(), manifestPath.end());
        if (wanted.size() > folders.size())
            continue;

        // The manifest folder must be the last folders of the path.
        const size_t start = folders.size() - wanted.size();
        if (!foldersMatchAt(folders, wanted, start, false))
            continue;

        // The plugin's folder is everything before the manifest folder.
        std::filesystem::path root;
        for (size_t i = 0; i < start; ++i)
            root /= folders[i];
        return root;
    }
    return std::nullopt;
}

// True if some file other than a plugin.json is one of the plugin's own files.
static bool hasPluginFiles(const std::vector<std::filesystem::path>& paths,
                           const std::filesystem::path& pluginRoot)
{
    for (const std::filesystem::path& path : paths)
    {
        if (path.filename() != "plugin.json" && isPluginFile(path, pluginRoot))
            return true;
    }
    return false;
}

// Adds root unless it is already there (a plugin can have manifests for several agents).
static void addRoot(std::vector<std::filesystem::path>& roots, const std::filesystem::path& root)
{
    if (std::find(roots.begin(), roots.end(), root) == roots.end())
        roots.push_back(root);
}

static std::vector<std::filesystem::path> findPluginRoots(
    const std::vector<std::filesystem::path>& paths)
{
    std::vector<std::filesystem::path> roots;
    std::vector<std::filesystem::path> maybeRoots;   // folders with a plain plugin.json

    for (const std::filesystem::path& path : paths)
    {
        if (std::optional<std::filesystem::path> root = pluginRootOfManifest(path))
            addRoot(roots, *root);
        else if (path.filename() == "plugin.json")
            maybeRoots.push_back(path.parent_path());

        // "my-extension/gemini-extension.json": the extension is "my-extension".
        if (path.filename() == "gemini-extension.json")
            addRoot(roots, path.parent_path());
    }

    // A plain plugin.json is the shared "Agent Plugins" format, but other projects use
    // that name too (e.g. Grafana plugins), and we can't read the file to check. So it
    // only counts when the folder also has plugin files, like skills/<name>/SKILL.md.
    for (const std::filesystem::path& root : maybeRoots)
    {
        if (hasPluginFiles(paths, root))
            addRoot(roots, root);
    }
    return roots;
}

static std::optional<ConfigType> classifyConfig(
    const std::filesystem::path& path,
    const std::vector<std::filesystem::path>& pluginRoots)
{
    // Inside a plugin, the plugin's layout comes first: its GEMINI.md or .mcp.json is
    // part of the plugin, not the project's own configuration.
    for (const std::filesystem::path& pluginRoot : pluginRoots)
    {
        if (isPluginFile(path, pluginRoot))
            return ConfigType::Plugin;
    }

    return classifyConfig(path);
}

std::optional<ConfigType> classifyConfig(const std::filesystem::path& path)
{
    const std::string fileName = path.filename().string();

    for (const NameRule& rule : nameRules)
    {
        if (fileName == rule.fileName)
            return rule.type;
    }

    for (const FolderRule& rule : folderRules)
    {
        if (matchesFileName(fileName, rule) && isInFolder(path, rule))
            return rule.type;
    }
    return std::nullopt; // Unknown config type
}

std::map<std::filesystem::path, ConfigType> 
    classifyConfigs(const std::vector<std::filesystem::path>& paths)
{
    // Get plugins first, as they contain other configuration types
    const std::vector<std::filesystem::path> pluginRoots = findPluginRoots(paths);
    std::map<std::filesystem::path, ConfigType> configs;

    for (const auto& path : paths)
    {
        auto type = classifyConfig(path, pluginRoots);
        if (!type)
            continue;
        configs[path] = *type;
    }
    return configs;
}
