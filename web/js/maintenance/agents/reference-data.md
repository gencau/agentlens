# reference-data.js

Classify the references once per file so sorting, badges and detail rows all use the same counts. Missing paths take precedence over the total broken count. An unknown path stays separate because the checker could not establish whether it was broken.

Group multiple broken references by the full SHA from path history. Count distinct source files separately from mentions and put commits affecting more files first. Missing history and unmatched globs cannot identify a common commit.
