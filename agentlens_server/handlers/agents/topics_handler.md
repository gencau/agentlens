# topics_handler (topics_handler.h, topics_handler.cpp)

The handler of `/api/topics`. It reads the context files and leaves the classification to `analytics/topics`.

## Design

- Only context files written in Markdown (`hasTopics` = `ConfigType::Context` and `hasReferences`): CLAUDE.md, AGENTS.md, copilot-instructions.md, etc. are the files the topic categories were defined on. Symlinks are skipped, as for references.
- Snapshots saved before blob shas were stored get them from the tree, fetched at most once per request and only if needed (the same fallback exists in `/api/references` via `blobShas`).
- `unclassified` lists headings no word list matched, most frequent first, to show what the word lists miss.
- `topics.json` is saved only when the snapshot is complete and every file was read.

### Version and limits

- `TOPICS_VERSION` (topics.json): raise when the headings' word lists in `analytics/topics.cpp` change.
  - 2: word lists checked against the paper's hand labels (see `methods/topics-classifier-evaluation.md`).
  - 3: discard older results that could omit files found when a partial tree is completed at the same commit.
- `MAX_UNCLASSIFIED = 40`: how many unclassified headings `/api/topics` lists.
