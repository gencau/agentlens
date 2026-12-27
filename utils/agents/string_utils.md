# string_utils (string_utils.h, string_utils.cpp)

Small text helpers used across the project: `startsWith`, `endsWith`, `contains`, `lowercase`, `trim`, `strip`, `splitLines`.

## Design

- **Why here.** Until December 2026 each module had its own `static` copies: `references.cpp` had all of them, and `topics.cpp`, `code_evolution.cpp`, `commit.cpp`, `config_types.cpp` and `parsers/frontmatter.cpp` repeated some. They live in `agentlens_utils` because both the core library and the server link it. Put a new helper here once a second module needs it; a helper about one topic (e.g. `lastPart` of a path in `references.cpp`) stays in its module.
- **The copies behaved the same**, with one exception kept from `references.cpp`: `splitLines` drops every `"\r"`, not only one before `"\n"`. A lone `"\r"` in the middle of a line is rare, and keeping that behaviour left the references results unchanged.
- **`std::string_view` for `startsWith`, `endsWith` and `contains`**, so they take a `std::string`, a string literal or a `string_view` (`config_types.cpp` compares with `string_view` suffixes) without copying.
- **`trim` removes spaces, tabs and `"\r"`, not `"\n"`**: it is used on lines that `splitLines` already cut.
- **`lowercase` is ASCII only.** `std::tolower` on each byte leaves UTF-8 bytes as they are. The cast to `unsigned char` matters: a UTF-8 byte is negative as a `char`, and `tolower` of a negative value is undefined behaviour.
- **Tests** are in `utils/tests/`, built as `agentlens_utils_tests`. `utils/CMakeLists.txt` declares the same googletest as `agentlens_core`; with FetchContent the first declaration of a name wins and the later one reuses it.
