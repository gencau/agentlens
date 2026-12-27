#include "permission_readers.h"

using nlohmann::json;

// Formats shared by several agents: .mcp.json (Claude Code, Copilot CLI) and the skills
// of .agents/skills (Codex, Gemini, Copilot, Cursor).

FilePermissions readSharedPermissions(const ConfigFile& file, const std::string& text)
{
    const std::string source = file.getPath().generic_string();
    const ConfigType type = file.getType();
    if (type != ConfigType::MCP && type != ConfigType::Skill)
        return FilePermissions{};

    const json document = documentOf(file, text);
    if (document.is_null())
        return notParsed();

    FilePermissions result;
    if (type == ConfigType::MCP)
    {
        McpServer server;
        server.source = source;
        server.appliesTo = file.getReadBy();
        server.status = RuleStatus::NeedsTrust;
        server.note = "Claude Code asks each user before it uses a project's servers";
        addMcpServers(result, server, valueAt(document, "mcpServers"));
        return result;
    }

    // Of the agents that read .agents/skills, only Copilot documents "allowed-tools".
    PermissionRule allowed;
    allowed.source = source;
    allowed.appliesTo = Agent::Copilot;
    allowed.scope = Scope::Skill;
    allowed.key = "allowed-tools";
    allowed.note = "pre-approved while it runs";
    addRules(result, allowed, toolList(valueAt(document, "allowed-tools")), true);
    return result;
}
