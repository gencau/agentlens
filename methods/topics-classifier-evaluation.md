# Evaluating the topics classifier against the paper's hand labels

The Topics tab in Analytics classifies the Markdown headings of context files into the 16 instruction categories defined by:

> Chatlatanagulchai et al., *Agent READMEs: An Empirical Study of Context Files for Agentic
> Coding*. <https://dl.acm.org/doi/10.1145/3840295>

This note records how well our classifier ([topics.cpp](../agentlens_server/analytics/topics.cpp))
agrees with the paper's own labels, and the changes that led to (`TOPICS_VERSION` 2).

## The Study vs AgentLens

### The Study
- **Categories.** Three LLMs suggested labels and people reviewed them, which gave 80 labels. Three people then merged them into 16 categories in 5 groups.
- **Hand labels.** Two people labelled the full content of 332 files independently, and a third settled disagreements. They agreed 80.3% of the time, for 2,069 labels in total. A label applies to the whole file: there is one set of categories per file, not one per heading.
- **Automated labels.** In research question 4, GPT-5 read each whole file with a prompt holding a description and examples of each category. Its micro-average F1 against the hand labels is 0.79.

### AgentLens
There's no regex classifier in the study to reuse. AgentLens matches word lists (regular expressions) against the H1 to H3 headings (see `topicRules()` in topics.cpp). A file's topics are the topics of its headings.

## Data

From the replication package, <https://github.com/woraamy/Agent-Context-File-Analysis>,
at commit `77b16a9a53c99efcda1c98c98c4afcd807f7227c` (2026-07-30):

- `datasets/derived/classification/inputs/final_am_classification_3.csv`: the hand labels, one row per file, with its GitHub URL.
- `raw_datasets/{agents,claude,copilot}_data_dump.csv`: the text of the files.
- `datasets/derived/classification/results/classification_report.txt`: GPT-5's scores.

The repository has no license, so none of its code or data is copied here. The scripts below download the data to score the classifier locally.

Although the paper describes the set as CLAUDE.md files, the labelled set mixes 118 CLAUDE.md, 94 AGENTS.md and 120 copilot-instructions.md files. Of the 332, 327 contain text; the other 5 are left out.

## Procedure

1. Pair each labelled row with its text: match owner, repository and path from `file_url` with the `raw/<owner>/<repo>/<path>` entries of the dumps (case-insensitive).
2. Map their label names to agentlens's topic names. Their spellings in the CSV are "Test", "Maintanability", "Claude/AI Integration" and "Deployment and Operations"; they map to `testing`, `maintenance`, `ai_integration` and `devops`. The rest map by name.
3. Run `findTopics()` from topics.cpp on each file.
4. For each topic, count:
   - true positives: we give the topic and people did;
   - false positives: we give it and people didn't;
   - false negatives: people did and we didn't.

   From these, compute precision, recall and F1 per topic, plus the micro average over all labels.
5. To find too-broad words, list the headings behind each topic's false positives. To find missing words, list the headings of the files where a label was missed.

The GPT-5 scores come from their report, on 332 files. Ours are on 327, so the comparison is close but not exact.

## Results

| | Precision | Recall | F1 |
|---|---|---|---|
| agentlens before (version 1) | 0.77 | 0.76 | 0.77 |
| agentlens after (version 2) | 0.79 | 0.78 | 0.79 |
| GPT-5 in the paper (whole files) | 0.73 | 0.86 | 0.79 |

Per topic, all 327 files:

| Topic | Labelled | F1 before | Precision after | Recall after | F1 after | GPT-5 F1 |
|---|---|---|---|---|---|---|
| System overview | 193 | 0.78 | 0.94 | 0.66 | 0.78 | 0.89 |
| AI integration | 78 | 0.55 | 0.55 | 0.55 | 0.55 | 0.48 |
| Documentation | 89 | 0.66 | 0.61 | 0.72 | 0.66 | 0.57 |
| Architecture | 221 | 0.91 | 0.90 | 0.92 | 0.91 | 0.93 |
| Implementation details | 230 | 0.83 | 0.80 | 0.88 | 0.84 | 0.89 |
| Build and run | 206 | 0.83 | 0.85 | 0.83 | 0.84 | 0.92 |
| Testing | 247 | 0.88 | 0.96 | 0.81 | 0.88 | 0.94 |
| Configuration and environments | 125 | 0.71 | 0.63 | 0.87 | 0.73 | 0.75 |
| DevOps | 60 | 0.68 | 0.60 | 0.87 | 0.71 | 0.72 |
| Development process | 213 | 0.84 | 0.91 | 0.77 | 0.83 | 0.83 |
| Project management | 18 | 0.35 | 0.35 | 0.50 | 0.41 | 0.42 |
| Maintenance | 146 | 0.16 | 0.84 | 0.40 | 0.55 | 0.56 |
| Debugging | 83 | 0.80 | 0.73 | 0.89 | 0.80 | 0.71 |
| Performance | 48 | 0.87 | 0.82 | 0.94 | 0.87 | 0.71 |
| Security | 47 | 0.75 | 0.69 | 0.81 | 0.75 | 0.74 |
| UI/UX | 29 | 0.62 | 0.52 | 0.76 | 0.62 | 0.56 |

Limited to the 304 files with at least one H1 to H3 heading under the title, version 2 scores 0.79 precision, 0.80 recall and 0.80 F1.

## Changes in version 2

Each change was scored alone before they were combined:

| Change | Reason | F1 effect |
|---|---|---|
| "code quality", "backward(s) compatibility" and "breaking change(s)" are Maintenance, no longer Implementation details | The paper defines Maintenance as improving readability and keeping code easy to change. "Code Quality" headings were the main missed case. | Maintenance 0.16 → 0.55 |
| The fallback word "task(s)" no longer means Project management | 18 false positives were "Common Tasks" or "Common Development Tasks", which are how-tos | Project management 0.35 → 0.41 |
| "setup", "requirements", "prerequisites", "dependencies" and "tools" count as Configuration only when no other word matches | "Testing Requirements" and "Pull Request Requirements" were counted as Configuration | Configuration 0.71 → 0.73 |
| "pipeline(s)", "infrastructure" and "operations" count as DevOps only when no other word matches | "Compiler Pipeline Architecture" and "Testing Infrastructure" were counted as DevOps | DevOps 0.68 → 0.71 |

`TOPICS_VERSION` in [topics_handler.cpp](../agentlens_server/handlers/topics_handler.cpp) went from 1 to 2, so topics.json files saved with the old word lists are computed again.

## Limits

- **Tuned and scored on the same files.** The changes were chosen by looking at errors on these 327 files, so the version 2 numbers are somewhat optimistic. Each change rests on the paper's category definitions or an obvious misreading. A held-out split would leave about 160 files on each side, too few for most topics. Ideally, an additional manually labelled set should be assessed against our classifier.
- **Headings only.** Recall is lower than GPT-5's by design. A file that explains testing under "Development" gets no Testing topic. System overview suffers most (recall 0.66), because many files open with an untitled description.
- **Small categories.** Project management (18 files), UI/UX (29), Security (47) and Performance (48) have few labels, so one file moves their scores by a few points.
- **What the labels count.** People labelled whole file contents. Where we score above GPT-5 (Debugging, Performance, Documentation, UI/UX), it's mostly because GPT-5 tagged many files people didn't. 

## Re-running

The scripts are in [scripts/topics/](scripts/topics/). From the repository root, after `cmake -B build`:

```sh
methods/scripts/topics/run.sh # the two tables
methods/scripts/topics/run.sh --why=maintenance,devops # plus the headings behind the errors
```

| File | What it does |
|---|---|
| `run.sh` | Downloads the four data files at the commit above, then runs the other three |
| `prep.py` | Pairs labels with texts (step 1) and maps label names (step 2) |
| `eval_driver.cpp` | Runs `findTopics()` on each file (step 3); it links only topics.cpp |
| `score.py` | Prints the tables (step 4), and with `--why=` the headings behind the errors (step 5) |

The data goes into `scripts/topics/data/`. It's about 18 MB and is downloaded only once.

## Possible next steps

- Read the first paragraph before the first heading, to catch untitled system overviews.
- Re-run this evaluation after any change to `topicRules()`, and raise `TOPICS_VERSION` when the results change.
