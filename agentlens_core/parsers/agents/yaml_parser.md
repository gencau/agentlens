# yaml_parser (yaml_parser.h, yaml_parser.cpp)

Parses YAML with yaml-cpp and converts it to `nlohmann::json`. Used for frontmatter and YAML files (`copilot-setup-steps.yml`).

## Design

- **yaml-cpp instead of a hand-written reader.** Frontmatter uses more of YAML than `key: value`: folded and literal descriptions (`description: >`), inline and block lists, quoted strings, nested maps (`metadata:`, Copilot `handoffs:`). yaml-cpp is the most used C++ YAML library and builds with FetchContent. Version 0.9.0.
- **Scalars are typed by YAML 1.2's core schema** (`yamlScalar`), not left as strings: `alwaysApply: true` must be a boolean for analyses. yaml-cpp doesn't type scalars itself, but tags plain ones `?`, and quoted or block ones `!`; only plain ones are typed. YAML 1.1's `yes`/`no`/`on`/`off` stay strings, as in 1.2. Numbers follow YAML too, so an unquoted `version: 1.10` is the float 1.1: write it quoted to keep the text.
- **Infinity and NaN stay text** (`.inf`, `.nan`): JSON has neither, and nlohmann would write them as null. Integers too big for 64 bits also stay text.
- **Limits, because the files come from any repository.** An alias (`*name`) repeats everything its anchor holds, so a few lines of nested aliases expand to billions of values (a "billion laughs" document). The conversion stops at `MAX_VALUES = 100000` values or `MAX_DEPTH = 64` levels and the document is then invalid (nullopt). Real configuration files are far below both.
- **Values longer than `MAX_NUMBER_LENGTH = 64` characters are never typed as numbers** and stay strings. `yamlScalar` checks numbers with `std::regex`, which is recursive in libc++ and libstdc++, so one value of hundreds of thousands of digits could use up the stack and crash the server: one value, so `MAX_VALUES` doesn't help. Real numbers in configuration files are a few characters long, and a 64-bit integer has at most 20 digits.
- Only the first document of a multi-document text is read.
- Map keys that aren't scalars are written back as YAML text; a duplicated key keeps its last value.
