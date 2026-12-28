# findings.js

- **Findings** (`permissionFindings`) comes before the matrix. Each group shows up to three findings initially. Open a row for the supporting declarations and source links.
  - Broad grants show the reach of each explicit grant and up to two narrower exceptions in the summary. The server determines coverage. The page filters exceptions for each agent and skips overridden ones.
  - Inherited tools counts distinct subagent files per agent with a parsed availability rule. Only an implicit `tools` allowance for `*` counts as inheritance. An explicit wildcard and an empty list both stay in the denominator. The details show exclusions, subagent modes and trust requirements. The parent’s own restrictions still apply.
  - Shared files with different rules uses `file_differences` for subagents, skills and commands. Groups with equivalent tool sets share a label since the server groups by rule index. For example, an explicit wildcard and an inherited wildcard give the same tool availability.
  - Different decisions uses `comparisons` to show subjects with at least two distinct repository decisions across agents. A missing rule alone cannot establish a difference in access. The matrix still shows all gaps.
  - Requires trust counts declarations per agent, including restrictions and settings. Overridden declarations and disabled servers and hooks are left out. Both the matrix and findings treat an applicable `disableAllHooks = true` as turning off the hooks for that agent.
  - Overridden grants groups permission grants by their only full restriction, using `sole_for`. Other restrictions can still cover part of the grant. The count describes the declarations and makes no prediction about runtime access.
