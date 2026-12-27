# starlark_parser (starlark_parser.h, starlark_parser.cpp)

Reads the top-level calls of a Starlark file whose arguments are literals. It is used for Codex's `.rules` files (`prefix_rule`, `network_rule`, `host_executable`; see `analytics/agents/permissions.md`).

## Design

- **A reader of literal calls, not a Starlark interpreter.** Codex's rules files are Starlark code, but in practice they are a list of calls with literal arguments, which is all the docs show. Evaluating Starlark (variables, loops, functions, `load`) would take a real interpreter, and running code from any repository is not something AgentLens does. Instead, a statement that isn't a literal call is reported as unread, with its line, and the caller lists it. Nothing is guessed.
- **What counts as a literal:** strings (`"x"`, `'x'`, triple-quoted, raw `r"x"`), integers, `True`, `False`, `None`, and lists or tuples of them. Both lists and tuples become JSON arrays. Operators (`"a" + "b"`), names (variables), dictionaries and floats make the statement unread.
- **Indented statements are unread**, even literal calls. An indented statement is inside a `for`, an `if` or a `def`: it may run many times, conditionally, or never.
- **One call per line.** A call must end its line (a `;` is allowed). Two calls on one line (`a(); b()`) make the whole line unread. That keeps the reader simple, and the docs never write it.
- **Statements are skipped the way Starlark reads them.** An unread statement runs to the end of its line, or further while a bracket is open, skipping strings and comments. So a broken statement whose bracket never closes takes in the lines after it, as it would in Starlark, where the file wouldn't load at all.
- **Escapes:** `\n`, `\t`, `\r`, `\\`, `\"` and `\'` are decoded. An unknown escape keeps its backslash (`"\d"` stays `\d`), as Python does, so regular expressions in strings stay as written.
- **Arguments without a name are kept** (`positional`). The caller decides what they mean: the Codex reader reports them, since every documented rule uses named arguments.

## Limits

- `MAX_DEPTH = 64`: lists nested deeper make the statement unread. This is the same value as the YAML parser's limit, for the same reason: recursion on untrusted input must stop.
- Integers longer than 18 digits make the statement unread, so `std::stoll` can't overflow.
- Line numbers are counted as the reader moves forward, not from the start of the file for each statement, so a large file stays linear.
