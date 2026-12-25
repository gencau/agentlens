"""Precision, recall and F1 of agentlens's topics against the paper's hand labels.

usage: score.py <labels.json> <ours.json> [--why=topic,topic,...]

labels.json comes from prep.py, ours.json from eval_driver. A file has a topic if any of its
headings has it. With --why=, also lists for each topic named:
- the headings behind its false positives (the words that are too broad), and
- the headings of the files where people gave the topic and we didn't (the missing words).
"""
import collections
import json
import sys

TOPICS = [
    "system_overview", "ai_integration", "documentation",
    "architecture", "implementation_details",
    "build_and_run", "testing", "configuration_and_environments", "devops",
    "development_process", "project_management",
    "maintenance", "debugging", "performance", "security", "ui_ux",
]
# GPT-5's F1 per topic, same order, from the replication package's
# datasets/derived/classification/results/classification_report.txt (332 files).
GPT5_F1 = [0.89, 0.48, 0.57, 0.93, 0.89, 0.92, 0.94, 0.75, 0.72, 0.83, 0.42, 0.56, 0.71, 0.71, 0.74, 0.56]
GPT5_MICRO_F1 = 0.79


def ratios(true_pos, false_pos, false_neg):
    precision = true_pos / (true_pos + false_pos) if true_pos + false_pos else 0.0
    recall = true_pos / (true_pos + false_neg) if true_pos + false_neg else 0.0
    f1 = 2 * precision * recall / (precision + recall) if precision + recall else 0.0
    return precision, recall, f1


def print_row(name, true_pos, false_pos, false_neg, gpt5):
    precision, recall, f1 = ratios(true_pos, false_pos, false_neg)
    labelled = true_pos + false_neg
    given = true_pos + false_pos
    print(f"{name:32} {precision:5.2f} {recall:6.2f} {f1:5.2f} {gpt5:8.2f} {labelled:8} {given:6}")


def print_table(title, ids, labels, ours):
    true_pos = collections.Counter()
    false_pos = collections.Counter()
    false_neg = collections.Counter()
    for i in ids:
        people = set(labels[i]["labels"])
        found = set(ours[i]["topics"])
        for topic in found & people:
            true_pos[topic] += 1
        for topic in found - people:
            false_pos[topic] += 1
        for topic in people - found:
            false_neg[topic] += 1

    print(f"\n{title}: {len(ids)} files")
    print(f"{'topic':32} {'prec':>5} {'recall':>6} {'F1':>5} {'GPT-5 F1':>8} {'labelled':>8} {'we say':>6}")
    for topic, gpt5 in zip(TOPICS, GPT5_F1):
        print_row(topic, true_pos[topic], false_pos[topic], false_neg[topic], gpt5)
    print_row("micro average", sum(true_pos.values()), sum(false_pos.values()),
              sum(false_neg.values()), GPT5_MICRO_F1)


def print_why(topic, ids, labels, ours):
    too_broad = collections.Counter()
    missed = collections.Counter()
    for i in ids:
        people = topic in labels[i]["labels"]
        found = topic in ours[i]["topics"]
        for heading in ours[i]["headings"]:
            if found and not people and topic in heading["topics"] and not heading["inherited"]:
                too_broad[heading["text"]] += 1
            if people and not found:
                missed[(heading["text"], ",".join(heading["topics"]) or "-")] += 1

    print(f"\n{topic}: headings behind the false positives")
    for text, count in too_broad.most_common(15):
        print(f"  {count:3}  {text}")
    print(f"{topic}: headings of the files we missed (and the topics we gave them)")
    for (text, given), count in missed.most_common(15):
        print(f"  {count:3}  {text}  [{given}]")


def main():
    with open(sys.argv[1]) as f:
        labels = json.load(f)
    with open(sys.argv[2]) as f:
        ours = json.load(f)

    ids = sorted(labels, key=int)
    with_headings = [i for i in ids if ours[i]["headings"]]
    print_table("All files", ids, labels, ours)
    print_table("Files with at least one H1-H3 heading under the title", with_headings, labels, ours)

    if len(sys.argv) == 4 and sys.argv[3].startswith("--why="):
        for topic in sys.argv[3][len("--why="):].split(","):
            print_why(topic, with_headings, labels, ours)


if __name__ == "__main__":
    main()
