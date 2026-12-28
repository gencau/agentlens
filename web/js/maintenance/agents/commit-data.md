# commit-data.js

A commit that changes several files counts once in the history but once per changed path in the file totals. Group by SHA before applying the selected type. Each selection keeps the original first date, including the empty periods before that type appeared. The chart, grid and table share the resulting series.

Keep the SHA on each grouped commit for the link to the last joint edit. Ignore repeated SHAs within one file so a duplicate cannot create a pair or inflate the counts.
