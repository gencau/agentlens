#pragma once

// Configuration types. Settings can also contain hooks.
// All others are only one type.
enum class ConfigType {
    Context,
    Command,
    Subagent,
    Skill,
    Settings,
    Hook,
    Rule,
    MCP
};