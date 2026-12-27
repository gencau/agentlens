# AgentLens

## Design notes for agents

Each code folder may have an `agents/` folder with one Markdown file per module (`<dir>/agents/<module>.md` for `<dir>/<module>.h` and `<module>.cpp`). It holds the design rationale: why the code is the way it is, trade-offs, limits and their values, history, and gotchas.

- Before changing a module, read its `agents/<module>.md` if there is one.
- Put any new "why" in that file, and create it if the module has none yet.
- Keep the file up to date when the code changes.

## Comments in source files

Comments say briefly what the code does, not why: a line or two above a function, type, field or constant, plus short input/output examples where they help. Rationale belongs in the module's `agents/` file. Explain a complex algorithm only if required. Naming variables and methods clearly avoids a useless comment.

## Code style

- C++17, kept simple: the author is learning C++ 17, so avoid advanced or unusual modern C++ constructs.
- Use named `static` functions instead of lambdas.
- Follow the existing style of the file you are editing.
- Absolutely no tabs. Anyone using tabs in this repo will face the wrath of an angry, menopausal woman. This could mean the end of AI.
- 4-space indentation, curly brackets on their own line.

## Build and test

```sh
cmake -B build
cmake --build build -j8
cd build && ctest
```

## Committing to GitHub
Nobody else but the humans commit code in here. Agent's code needs to be checked by the human on duty before committing.

## Rules to keep

- The GitHub token comes only from the `GITHUB_TOKEN` environment variable. Never log it or the Authorization header, and never put it in tracked files.
- When a change alters a cached result, raise its `*_VERSION` constant in its handler,
  `agentlens_server/handlers/*_handler.cpp` (see `handlers/agents/handler_common.md`).
- After changing the topic word lists, re-run `methods/scripts/topics/run.sh` and update `methods/topics-classifier-evaluation.md`.
- When a limit changes or a new one is added, update `limitations.md`.
