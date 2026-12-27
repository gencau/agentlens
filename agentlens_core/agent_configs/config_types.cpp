#include <algorithm>
#include <string>

#include "config_types.h"
#include "../../utils/string_utils.h"

// Path rules that classify agent configuration files for Claude Code, Codex, Gemini CLI,
// GitHub Copilot and Cursor.

// A file with one of these names is configuration wherever it is in the repository.
struct NameRule
{
    std::string_view fileName;
    ConfigType type;
    Agents writtenFor;           // whose format it is; 0 for a shared format
    Agents readBy;               // every agent that reads it, including writtenFor
};

constexpr NameRule nameRules[] = {
    {"AGENTS.md",             ConfigType::Context,  0,             Agent::Codex | Agent::Copilot | Agent::Cursor},  // open standard
    {"AGENTS.override.md",    ConfigType::Context,  Agent::Codex,  Agent::Codex},                    // read instead of AGENTS.md
    {"CLAUDE.md",             ConfigType::Context,  Agent::Claude, Agent::Claude | Agent::Copilot | Agent::Cursor},
    {"CLAUDE.local.md",       ConfigType::Context,  Agent::Claude, Agent::Claude},                   // personal, usually not committed
    {"GEMINI.md",             ConfigType::Context,  Agent::Gemini, Agent::Gemini | Agent::Copilot},  // Copilot CLI
    {".mcp.json",             ConfigType::MCP,      0,             Agent::Claude | Agent::Copilot},  // shared: Claude at the repository root, Copilot CLI
    {"gemini-extension.json", ConfigType::Plugin,   Agent::Gemini, Agent::Gemini},                   // an extension's manifest
    {".cursorrules",          ConfigType::Context,  Agent::Cursor, Agent::Cursor},                   // older, before .cursor/rules
    {".cursorignore",         ConfigType::Settings, Agent::Cursor, Agent::Cursor},                   // files the agent must not read
    {".cursorindexingignore", ConfigType::Settings, Agent::Cursor, Agent::Cursor},                   // files left out of the index
    {".geminiignore",         ConfigType::Settings, Agent::Gemini, Agent::Gemini},                   // files the agent's tools leave out
};

// A file inside a folder. The folder can be anywhere in the repository:
// "packages/web/.claude/agents" matches ".claude/agents".
struct FolderRule
{
    std::string_view folder;     // one or more folders, e.g. ".claude/agents"
    std::string_view fileName;   // the exact file name, or "" to match on suffix instead
    std::string_view suffix;     // the end of the file name, e.g. ".md"; used when fileName is ""
                                 // (both "" matches every file in the folder)
    bool subfolders;             // true: files in subfolders of folder count too
    ConfigType type;
    Agents writtenFor;           // whose format it is; 0 for a shared format
    Agents readBy;               // every agent that reads it, including writtenFor
};

constexpr FolderRule folderRules[] = {
    // Context
    {".github",              "copilot-instructions.md", "",                 false, ConfigType::Context,  Agent::Copilot, Agent::Copilot},

    // Commands
    {".claude/commands",     "",                        ".md",              true,  ConfigType::Command,  Agent::Claude,  Agent::Claude | Agent::Copilot},   // Copilot CLI
    {".gemini/commands",     "",                        ".toml",            true,  ConfigType::Command,  Agent::Gemini,  Agent::Gemini},
    {".github/prompts",      "",                        ".prompt.md",       false, ConfigType::Command,  Agent::Copilot, Agent::Copilot},                   // in VS Code
    {".cursor/commands",     "",                        ".md",              false, ConfigType::Command,  Agent::Cursor,  Agent::Cursor},                    // in older docs only

    // Subagents
    {".claude/agents",       "",                        ".md",              true,  ConfigType::Subagent, Agent::Claude,  Agent::Claude | Agent::Copilot | Agent::Cursor},   // Copilot CLI
    {".codex/agents",        "",                        ".toml",            true,  ConfigType::Subagent, Agent::Codex,   Agent::Codex},
    {".gemini/agents",       "",                        ".md",              false, ConfigType::Subagent, Agent::Gemini,  Agent::Gemini},
    {".github/agents",       "",                        ".md",              false, ConfigType::Subagent, Agent::Copilot, Agent::Copilot},                   // *.agent.md or *.md
    {".github/chatmodes",    "",                        ".chatmode.md",     false, ConfigType::Subagent, Agent::Copilot, Agent::Copilot},                   // older name
    {".cursor/agents",       "",                        ".md",              false, ConfigType::Subagent, Agent::Cursor,  Agent::Cursor},

    // Skills: one folder per skill, with a SKILL.md in it
    {".claude/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill,    Agent::Claude,  Agent::Claude | Agent::Copilot | Agent::Cursor},
    {".agents/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill,    0,              Agent::Codex | Agent::Gemini | Agent::Copilot | Agent::Cursor},
    {".codex/skills",        "SKILL.md",                "",                 true,  ConfigType::Skill,    Agent::Codex,   Agent::Codex | Agent::Cursor},
    {".gemini/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill,    Agent::Gemini,  Agent::Gemini},
    {".github/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill,    Agent::Copilot, Agent::Copilot},
    {".cursor/skills",       "SKILL.md",                "",                 true,  ConfigType::Skill,    Agent::Cursor,  Agent::Cursor},

    // Settings
    {".claude",              "settings.json",           "",                 false, ConfigType::Settings, Agent::Claude,  Agent::Claude | Agent::Copilot | Agent::Cursor},    // also holds hooks, which Copilot and Cursor run
    {".claude",              "settings.local.json",     "",                 false, ConfigType::Settings, Agent::Claude,  Agent::Claude | Agent::Copilot | Agent::Cursor},    // personal
    {".codex",               "config.toml",             "",                 false, ConfigType::Settings, Agent::Codex,   Agent::Codex},                     // also MCP, hooks
    {".gemini",              "settings.json",           "",                 false, ConfigType::Settings, Agent::Gemini,  Agent::Gemini},                    // also MCP, hooks
    {".github/copilot",      "settings.json",           "",                 false, ConfigType::Settings, Agent::Copilot, Agent::Copilot},                   // Copilot CLI
    {".github/copilot",      "settings.local.json",     "",                 false, ConfigType::Settings, Agent::Copilot, Agent::Copilot},                   // Copilot CLI, personal
    {".github",              "allowed_models.txt",      "",                 false, ConfigType::Settings, Agent::Copilot, Agent::Copilot},                   // Copilot CLI: the models allowed
    {".github/workflows",    "copilot-setup-steps.yml", "",                 false, ConfigType::Settings, Agent::Copilot, Agent::Copilot},                   // cloud agent
    {".codex/rules",         "",                        ".rules",           false, ConfigType::Settings, Agent::Codex,   Agent::Codex},                     // command permissions
    {".gemini/policies",     "",                        ".toml",            false, ConfigType::Settings, Agent::Gemini,  Agent::Gemini},                    // command permissions
    {".cursor",              "permissions.json",        "",                 false, ConfigType::Settings, Agent::Cursor,  Agent::Cursor},                    // command permissions
    {".cursor",              "sandbox.json",            "",                 false, ConfigType::Settings, Agent::Cursor,  Agent::Cursor},                    // sandbox: file and network access
    {".cursor",              "cli.json",                "",                 false, ConfigType::Settings, Agent::Cursor,  Agent::Cursor},                    // older CLI permissions
    {".cursor",              "environment.json",        "",                 false, ConfigType::Settings, Agent::Cursor,  Agent::Cursor},                    // cloud agents
    {".cursor",              "worktrees.json",          "",                 false, ConfigType::Settings, Agent::Cursor,  Agent::Cursor},                    // setup of parallel agents

    // Hooks
    {".codex",               "hooks.json",              "",                 false, ConfigType::Hook,     Agent::Codex,   Agent::Codex},
    {".github/hooks",        "",                        ".json",            false, ConfigType::Hook,     Agent::Copilot, Agent::Copilot},
    {".cursor",              "hooks.json",              "",                 false, ConfigType::Hook,     Agent::Cursor,  Agent::Cursor},

    // Rules: instructions that only apply to some files
    {".claude/rules",        "",                        ".md",              true,  ConfigType::Rule,     Agent::Claude,  Agent::Claude | Agent::Copilot},   // Copilot CLI
    {".github/instructions", "",                        ".instructions.md", true,  ConfigType::Rule,     Agent::Copilot, Agent::Copilot},
    {".cursor/rules",        "",                        ".mdc",             true,  ConfigType::Rule,     Agent::Cursor,  Agent::Cursor},

    // MCP servers
    {".github",              "mcp.json",                "",                 false, ConfigType::MCP,      Agent::Copilot, Agent::Copilot},                   // Copilot CLI
    {".vscode",              "mcp.json",                "",                 false, ConfigType::MCP,      Agent::Copilot, Agent::Copilot},                   // in VS Code
    {".cursor",              "mcp.json",                "",                 false, ConfigType::MCP,      Agent::Cursor,  Agent::Cursor},

    // Plugins: the manifests (see manifestFolders) and marketplaces, which list plugins.
    // A plugin's other files are in pluginRules below.
    {".claude-plugin",       "plugin.json",             "",                 false, ConfigType::Plugin,   Agent::Claude,  Agent::Claude | Agent::Codex | Agent::Copilot},
    {".codex-plugin",        "plugin.json",             "",                 false, ConfigType::Plugin,   Agent::Codex,   Agent::Codex},
    {".cursor-plugin",       "plugin.json",             "",                 false, ConfigType::Plugin,   Agent::Cursor,  Agent::Cursor | Agent::Codex},
    {".plugin",              "plugin.json",             "",                 false, ConfigType::Plugin,   Agent::Copilot, Agent::Copilot},                   // older format
    {".github/plugin",       "plugin.json",             "",                 false, ConfigType::Plugin,   Agent::Copilot, Agent::Copilot},
    {".claude-plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin,   Agent::Claude,  Agent::Claude | Agent::Codex | Agent::Copilot},
    {".cursor-plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin,   Agent::Cursor,  Agent::Cursor | Agent::Codex},
    {".plugin",              "marketplace.json",        "",                 false, ConfigType::Plugin,   Agent::Copilot, Agent::Copilot},
    {".github/plugin",       "marketplace.json",        "",                 false, ConfigType::Plugin,   Agent::Copilot, Agent::Copilot},
    {".agents/plugins",      "marketplace.json",        "",                 false, ConfigType::Plugin,   Agent::Codex,   Agent::Codex},
    {".agents/plugins",      "api_marketplace.json",    "",                 false, ConfigType::Plugin,   Agent::Codex,   Agent::Codex},
};

// The folders a plugin's manifest (plugin.json) can be in, relative to the plugin's
// folder: "my-plugin/.codex-plugin/plugin.json" is a plugin in "my-plugin".
// The agents are the ones a plugin with that manifest is written for and read by.
struct ManifestFolder
{
    std::string_view folder;
    Agents writtenFor;
    Agents readBy;
};

constexpr ManifestFolder manifestFolders[] = {
    {".claude-plugin",   Agent::Claude,  Agent::Claude | Agent::Codex | Agent::Copilot},
    {".codex-plugin",    Agent::Codex,   Agent::Codex},
    {".cursor-plugin",   Agent::Cursor,  Agent::Cursor | Agent::Codex},
    {".plugin",          Agent::Copilot, Agent::Copilot},       // older format
    {".github/plugin",   Agent::Copilot, Agent::Copilot},
};

// The two manifests that are not in a manifest folder.
constexpr ManifestFolder agentPluginsManifest = {"", 0, Agent::Codex | Agent::Copilot};   // plain plugin.json, an open standard
constexpr ManifestFolder geminiExtensionManifest = {"", Agent::Gemini, Agent::Gemini};    // gemini-extension.json

// The files of a plugin or extension. Here the folder is relative to the plugin's own
// folder and must be at the top: for a plugin in "my-plugin", "commands" matches
// "my-plugin/commands/review.md" but not "my-plugin/docs/commands/review.md".
// "" is the plugin's folder. The agent columns are 0: a plugin's files are for the
// agents its manifests are for (see findPluginRoots).
constexpr FolderRule pluginRules[] = {
    {"commands",             "",                        ".md",              true,  ConfigType::Plugin, 0, 0},    // Claude
    {"commands",             "",                        ".toml",            true,  ConfigType::Plugin, 0, 0},    // Gemini
    {"agents",               "",                        ".md",              true,  ConfigType::Plugin, 0, 0},    // Claude, Cursor
    {"rules",                "",                        ".mdc",             true,  ConfigType::Plugin, 0, 0},    // Cursor
    {"rules",                "",                        ".md",              true,  ConfigType::Plugin, 0, 0},    // Cursor
    {"skills",               "SKILL.md",                "",                 true,  ConfigType::Plugin, 0, 0},    // Claude, Gemini
    {"hooks",                "hooks.json",              "",                 false, ConfigType::Plugin, 0, 0},    // Claude, Gemini
    {"",                     "hooks.json",              "",                 false, ConfigType::Plugin, 0, 0},    // Copilot
    {"",                     ".mcp.json",               "",                 false, ConfigType::Plugin, 0, 0},    // Claude, Codex, Copilot
    {"",                     "mcp.json",                "",                 false, ConfigType::Plugin, 0, 0},    // Agent Plugins format
    {".github",              "mcp.json",                "",                 false, ConfigType::Plugin, 0, 0},    // Copilot
    {"",                     "lsp.json",                "",                 false, ConfigType::Plugin, 0, 0},    // Copilot: language servers
    {".github",              "lsp.json",                "",                 false, ConfigType::Plugin, 0, 0},    // Copilot: language servers
    {"",                     ".app.json",               "",                 false, ConfigType::Plugin, 0, 0},    // Codex: apps
    {"",                     "SKILL.md",                "",                 false, ConfigType::Plugin, 0, 0},    // Copilot: a plugin that is one skill
    {"",                     "GEMINI.md",               "",                 false, ConfigType::Plugin, 0, 0},    // Gemini
    {"",                     "plugin.json",             "",                 false, ConfigType::Plugin, 0, 0},    // Agent Plugins format: the manifest
    {"com.github.copilot",   "",                        "",                 true,  ConfigType::Plugin, 0, 0},    // Agent Plugins format, Copilot part: every file
};

// Each agent's name, in the order of the Agent bits.
struct AgentName
{
    Agents agent;
    std::string_view name;
};

constexpr AgentName agentNameList[] = {
    {Agent::Claude,  "Claude"},
    {Agent::Codex,   "Codex"},
    {Agent::Gemini,  "Gemini"},
    {Agent::Copilot, "Copilot"},
    {Agent::Cursor,  "Cursor"},
};

std::vector<std::string_view> agentNames(Agents agents)
{
    std::vector<std::string_view> names;
    for (const AgentName& entry : agentNameList)
    {
        // & keeps only the bits set in both: non-zero if this agent's bit is in agents.
        if ((agents & entry.agent) != 0)
            names.push_back(entry.name);
    }
    return names;
}

std::optional<Agents> agentFromString(std::string_view name)
{
    for (const AgentName& entry : agentNameList)
    {
        if (entry.name == name)
            return entry.agent;
    }
    return std::nullopt;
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

// The agents a plugin is written for and read by.
struct PluginAgents
{
    Agents writtenFor = 0;
    Agents readBy = 0;
};

// A plugin's folder and its agents.
struct PluginRoot
{
    std::filesystem::path folder;
    PluginAgents agents;
};

// Adds a manifest's agents to a plugin's: a plugin with .claude-plugin and .codex-plugin
// manifests is written for both Claude and Codex.
static void addManifest(PluginAgents& plugin, const ManifestFolder& manifest)
{
    plugin.writtenFor |= manifest.writtenFor;
    plugin.readBy |= manifest.readBy;
}

// For a plugin.json in one of manifestFolders, the plugin it belongs to:
// "plugins/legal/.github/plugin/plugin.json" gives "plugins/legal", read by Copilot.
static std::optional<PluginRoot> pluginOfManifest(const std::filesystem::path& path)
{
    if (path.filename() != "plugin.json")
        return std::nullopt;

    const std::filesystem::path parent = path.parent_path();
    const std::vector<std::filesystem::path> folders(parent.begin(), parent.end());
    for (const ManifestFolder& manifestFolder : manifestFolders)
    {
        const std::filesystem::path manifestPath(manifestFolder.folder);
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
        PluginRoot plugin;
        plugin.folder = root;
        addManifest(plugin.agents, manifestFolder);
        return plugin;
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

// The plugins' folders, each with its agents. A plugin with manifests for several
// agents (e.g. .claude-plugin and .codex-plugin) is for all of them.
static std::map<std::filesystem::path, PluginAgents> findPluginRoots(
    const std::vector<std::filesystem::path>& paths)
{
    std::map<std::filesystem::path, PluginAgents> roots;
    std::vector<std::filesystem::path> maybeRoots;   // folders with a plain plugin.json

    for (const std::filesystem::path& path : paths)
    {
        // roots[folder] starts with no agents for a new folder; each manifest adds its own.
        if (std::optional<PluginRoot> plugin = pluginOfManifest(path))
        {
            roots[plugin->folder].writtenFor |= plugin->agents.writtenFor;
            roots[plugin->folder].readBy |= plugin->agents.readBy;
        }
        else if (path.filename() == "plugin.json")
            maybeRoots.push_back(path.parent_path());

        // "my-extension/gemini-extension.json": the extension is "my-extension".
        if (path.filename() == "gemini-extension.json")
            addManifest(roots[path.parent_path()], geminiExtensionManifest);
    }

    // A plain plugin.json ("Agent Plugins" format) only counts when the folder also has
    // plugin files, like skills/<name>/SKILL.md.
    for (const std::filesystem::path& root : maybeRoots)
    {
        if (hasPluginFiles(paths, root))
            addManifest(roots[root], agentPluginsManifest);
    }
    return roots;
}

// One file on its own: its type and agents from the name and folder rules.
static std::optional<ClassifiedConfig> classifyOne(const std::filesystem::path& path)
{
    const std::string fileName = path.filename().string();

    for (const NameRule& rule : nameRules)
    {
        if (fileName == rule.fileName)
            return ClassifiedConfig{rule.type, rule.writtenFor, rule.readBy};
    }

    for (const FolderRule& rule : folderRules)
    {
        if (matchesFileName(fileName, rule) && isInFolder(path, rule))
            return ClassifiedConfig{rule.type, rule.writtenFor, rule.readBy};
    }
    return std::nullopt; // Unknown config type
}

static std::optional<ClassifiedConfig> classifyOne(
    const std::filesystem::path& path,
    const std::map<std::filesystem::path, PluginAgents>& pluginRoots)
{
    // A file inside a plugin is a Plugin file, e.g. the plugin's GEMINI.md or .mcp.json.
    for (const auto& [pluginRoot, agents] : pluginRoots)
    {
        if (isPluginFile(path, pluginRoot))
            return ClassifiedConfig{ConfigType::Plugin, agents.writtenFor, agents.readBy};
    }

    return classifyOne(path);
}

std::optional<ConfigType> classifyConfig(const std::filesystem::path& path)
{
    std::optional<ClassifiedConfig> config = classifyOne(path);
    if (!config)
        return std::nullopt;
    return config->type;
}

std::map<std::filesystem::path, ClassifiedConfig> 
    classifyConfigs(const std::vector<std::filesystem::path>& paths)
{
    // Find the plugins first, then classify each file
    const std::map<std::filesystem::path, PluginAgents> pluginRoots = findPluginRoots(paths);
    std::map<std::filesystem::path, ClassifiedConfig> configs;

    for (const auto& path : paths)
    {
        auto config = classifyOne(path, pluginRoots);
        if (!config)
            continue;
        configs[path] = *config;
    }
    return configs;
}
