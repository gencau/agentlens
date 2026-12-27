#pragma once

#include <string>
#include <vector>
#include <nlohmann/json.hpp>

// Reads the top-level function calls of a Starlark file, such as Codex's ".rules" files,
// when their arguments are literals: strings, integers, True, False, None, and lists or
// tuples of them. Nothing is evaluated: a statement that is anything else (an assignment,
// a loop, a call with a variable as argument, an indented call inside a block) is reported
// as unread.

// One call: prefix_rule(pattern = ["git", "push"], decision = "prompt")
//     -> function "prefix_rule", keywords {"pattern": ["git", "push"], "decision": "prompt"}
struct StarlarkCall
{
    std::string function;
    nlohmann::json positional = nlohmann::json::array();    // the arguments without a name, in order
    nlohmann::json keywords = nlohmann::json::object();     // name -> value
    int line = 0;                                           // where the call starts, from 1
};

// A statement that couldn't be read, by its first line.
// "x = 1" on line 3 -> line 3, text "x = 1"
struct StarlarkStatement
{
    int line = 0;
    std::string text;
};

struct StarlarkFile
{
    std::vector<StarlarkCall> calls;
    std::vector<StarlarkStatement> unread;
};

// The calls of text, in order, and the statements that aren't literal calls.
StarlarkFile readStarlarkCalls(const std::string& text);
