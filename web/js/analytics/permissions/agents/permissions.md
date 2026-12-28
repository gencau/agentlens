# permissions.js

- **Permissions shows what stands out, not each file** (Analytics, fourth tab, from `/api/permissions`).
  - History, December 2026:
    - The first version had one section per agent. A record counted for every agent in its `applies_to`, so Claude's settings hooks and `.claude/agents` files appeared three times.
    - The second showed each record once, by file, with an agent filter.
    - Both listed every file's details, which the repository itself shows. What a reader wants is the pattern: what is allowed or denied, what one agent may do and another may not, and rules that contradict each other.

- Files are linked only where they are needed to act (findings, conflicts, no effect), and in the closed list of files read. In the table, they are named after a row or listed in its tooltip.

The view consumes a single report from `permission-data.js`. Its file lookup supplies the source links for findings, conflicts and ignored declarations.
