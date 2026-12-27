# frontmatter (frontmatter.h, frontmatter.cpp)

Reads the YAML block at the top of a Markdown file (`---` ... `---`) into JSON fields, and gives back the text after it.

## Design

- **Which files have one.** Skills (`SKILL.md`: `name` and `description` required) and Claude subagents (`name`, `description`) always do. Commands, Copilot prompts and agents, and rules usually do, with optional fields (`description`, `tools` or `allowed-tools`, `model`, `globs`/`paths`/`applyTo`). Cursor commands and context files usually don't.
- **A block that isn't valid YAML is read line by line** (`strictYaml` false). Cursor writes unquoted globs such as `globs: *.ts, **/*.tsx`. In YAML, a value starting with `*` is an alias, so the whole block fails to parse, though Cursor itself reads it. Rejecting such files would lose most Cursor rules, so the fallback reads top-level `key: value` lines and `- item` lists, typing plain values as YAML would (`yamlScalar`: `alwaysApply: false` stays a boolean). Nested maps are skipped in that mode.
- **Same rules as references.cpp's frontmatter reading**: the first line must be `---`, and a block that is never closed isn't a frontmatter. `...` also closes it, as in YAML. A byte order mark and Windows line ends are accepted.
- **An empty block** (`---` then `---`) is present with no fields.

## Gotchas

- `analytics/references.cpp` and `analytics/code_evolution.cpp` (in agentlens_server) still have their own small frontmatter readers for globs and `alwaysApply`. They could move to this one; it wasn't done when the parsers were added, to keep that change to the core library.
