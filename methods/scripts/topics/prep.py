"""Pairs each hand-labelled file of the replication package with its text.

usage: prep.py <data folder> <output folder>

Reads final_am_classification_3.csv and the three *_data_dump.csv files from the data folder.
Writes <output>/files/<id>.md (the text) and <output>/labels.json:
{"<id>": {"url": ..., "source": ..., "labels": [agentlens topic names]}}.
"""
import csv
import json
import os
import sys

csv.field_size_limit(10**9)  # some files are long

# Their label spellings, as written in the CSV, to agentlens's topic names (toString in topics.cpp).
TOPIC_NAMES = {
    "System Overview": "system_overview",
    "Claude/AI Integration": "ai_integration",
    "Documentation": "documentation",
    "Architecture": "architecture",
    "Implementation Details": "implementation_details",
    "Build & Run": "build_and_run",
    "Test": "testing",
    "Configuration & Environment": "configuration_and_environments",
    "Deployment and Operations": "devops",
    "Development Process": "development_process",
    "Project Management": "project_management",
    "Maintanability": "maintenance",
    "Debugging": "debugging",
    "Performance": "performance",
    "Security": "security",
    "UI/UX": "ui_ux",
}
DUMPS = ["agents_data_dump.csv", "claude_data_dump.csv", "copilot_data_dump.csv"]


def read_texts(data):
    """(owner, repo, path) in lower case -> file text, from the dumps' raw/<owner>/<repo>/<path>."""
    texts = {}
    for dump in DUMPS:
        with open(os.path.join(data, dump), newline="") as f:
            for row in csv.DictReader(f):
                parts = row["file_path"].split("/")
                key = (parts[1].lower(), parts[2].lower(), "/".join(parts[3:]).lower())
                texts[key] = row["content"]
    return texts


def main():
    data, out = sys.argv[1], sys.argv[2]
    texts = read_texts(data)
    os.makedirs(os.path.join(out, "files"), exist_ok=True)

    labels = {}
    missing = []
    with open(os.path.join(data, "final_am_classification_3.csv"), newline="") as f:
        for row in csv.DictReader(f):
            # https://github.com/<owner>/<repo>/blob/<ref>/<path>
            path = row["file_url"].split("/blob/", 1)[1].split("/", 1)[1]
            key = (row["repository_owner"].lower(), row["repository_name"].lower(), path.lower())
            if key not in texts:
                missing.append(row["file_url"])
                continue

            with open(os.path.join(out, "files", row["#"] + ".md"), "w") as md:
                md.write(texts[key])
            names = set()
            for column, value in row.items():
                if column.startswith("Label") and value and value.strip():
                    names.add(TOPIC_NAMES[value.strip()])
            labels[row["#"]] = {"url": row["file_url"], "source": row["source_dataset"],
                                "labels": sorted(names)}

    with open(os.path.join(out, "labels.json"), "w") as f:
        json.dump(labels, f, indent=1)
    print(f"{len(labels)} files paired, {len(missing)} without text:")
    for url in missing:
        print("  " + url)


if __name__ == "__main__":
    main()
