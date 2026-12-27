# topics (topics.h, topics.cpp)

Classifies what a context file (CLAUDE.md, AGENTS.md, copilot-instructions.md, ...) talks about by reading its Markdown headings and matching their words against per-topic word lists. The results feed the Topics tab in Analytics; `handlers/topics_handler.cpp` caches them under `TOPICS_VERSION`, so a change to the rules or to the output should raise that version.

## Design

- **Source of the 16 topics.** `Topic` is the set of instruction categories from Chatlatanagulchai et al., *Agent READMEs: An Empirical Study of Context Files for Agentic Coding* (<https://dl.acm.org/doi/10.1145/3840295>). The enum's groups (General, Implementation, Build, Management, Quality) and order follow the paper, and `allTopics()` / `topicNames()` keep that order in the JSON.
- **Headings, not full text.** The paper's labels were themselves built from the files' H1 and H2 titles, so classifying by heading is close to how the categories were made. It is still rougher than reading the whole section: a section may cover more than its title says. How well this agrees with the paper's hand labels, and the rule changes that came from that comparison, are in [topics-classifier-evaluation.md](../../../methods/topics-classifier-evaluation.md).
- **`findHeadings` skips fenced code blocks and YAML frontmatter.** Headings there are examples or metadata, not sections of the file.
- **`MAX_TOPIC_LEVEL` = 3.** H4 and deeper headings are details inside a section, not topics of their own.
- **`cleanHeading`** keeps only ASCII letters and digits (lower-cased) and turns `&` into "and"; everything else (punctuation, emoji, accented letters) separates words. This lets the word lists match whole words with `\b` regardless of numbering or decoration ("## 🧪 3. Build & Test (CI/CD)" -> "build and test ci cd").
- **Generic vs specific rules (`TopicRule::generic`).** Some words only say what a heading is about when nothing more specific is present. A generic rule counts only when no specific rule matched (`classifyHeading` returns the specific set if non-empty, else the generic set). Examples:
  - "Guidelines", "Rules", "Conventions", ... -> ImplementationDetails, but "Testing Guidelines" is about testing.
  - "files" -> Architecture, but "Config Files" is about configuration.
  - "setup", "requirements", "dependencies", "tools" -> ConfigurationAndEnvironments, but "Testing Requirements" is about testing and "Pull Request Requirements" about the development process.
  - "pipelines", "infrastructure", "operations" -> DevOps, but "Compiler Pipeline Architecture" is about architecture and "Testing Infrastructure" about testing. A heading with only the generic word ("Query Pipeline") still counts as DevOps.
  - "workflow", "process" -> DevelopmentProcess; "commands", "scripts" -> BuildAndRun; "overview", "about", ... -> SystemOverview.
- **"tasks" is deliberately not a ProjectManagement word**: "Common Tasks" sections are how-tos, not planning.
- **"code quality" is a Maintenance word, not ImplementationDetails**: the paper's Maintenance category is about readability and keeping code easy to change.
- **Title detection in `findTopics`.** A first H1 that names the file or project ("# CLAUDE.md", "# Acme API") is a title, not a section. It is treated as the title when it is the only H1 and has headings under it, or when it matches no topic.
- **Inheritance in `findTopics`.** A heading whose words match no topic belongs to the nearest enclosing section that has topics ("### Odds and Ends" under "## Coding Guidelines" gets ImplementationDetails) and is marked `inherited`. `sections[level]` holds the current section's topics per level; a new heading clears the deeper levels.
- **Multiple topics per heading** are allowed ("Build and Test Commands" is BuildAndRun and Testing).

## Gotchas

- The word lists in `topicRules()` are joined into one regex per rule by `anyOf`, wrapped in `\b(...)\b`. Each list entry must be a whole-word alternative written in cleaned form (lower case, no punctuation, "&" already turned into "and"), e.g. "dos and don ts".
- Changing a word list changes the output for existing repositories: raise `TOPICS_VERSION` in `handlers/topics_handler.cpp` so cached results are recomputed. The scores in the methods write-up are for the current lists.
