#!/bin/bash
# Scores agentlens's topics classifier against the hand labels of the Agent READMEs paper.
# See methods/topics-classifier-evaluation.md.
#
# usage: methods/scripts/topics/run.sh [--why=topic,topic,...]
#
# Needs a configured build folder (cmake -B build) for nlohmann/json, a C++17 compiler and python3.
# The paper's data is downloaded into data/ next to this script, which git ignores: the
# replication package has no license, so it stays out of the repository.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
DATA="$HERE/data"
# The replication package, at the commit this evaluation used.
COMMIT=77b16a9a53c99efcda1c98c98c4afcd807f7227c
RAW="https://raw.githubusercontent.com/woraamy/Agent-Context-File-Analysis/$COMMIT"

mkdir -p "$DATA/download"
for file in datasets/derived/classification/inputs/final_am_classification_3.csv \
            raw_datasets/agents_data_dump.csv \
            raw_datasets/claude_data_dump.csv \
            raw_datasets/copilot_data_dump.csv; do
    target="$DATA/download/$(basename "$file")"
    if [ ! -s "$target" ]; then
        echo "Downloading $file"
        curl -sSfL -o "$target" "$RAW/$file"
    fi
done

python3 -I "$HERE/prep.py" "$DATA/download" "$DATA"

"${CXX:-c++}" -std=c++17 -O1 \
    -I"$ROOT/agentlens_server" -I"$ROOT/build/_deps/json-src/include" \
    "$HERE/eval_driver.cpp" "$ROOT/agentlens_server/analytics/topics.cpp" \
    -o "$DATA/eval_driver"
"$DATA/eval_driver" "$DATA/files" > "$DATA/ours.json"

python3 -I "$HERE/score.py" "$DATA/labels.json" "$DATA/ours.json" "$@"
