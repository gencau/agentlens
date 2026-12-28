# joint-edits-data.js

Two distinct commits are the minimum evidence of repeated joint edits. A commit touching more than ten observed configuration paths can generate dozens of incidental pairs. Exclude those commits from all pair counts before filtering. The chart still includes them.

Index eligible commits by file and count partners one file at a time to avoid constructing a matrix of all configuration files. Rank by shared commits, then prefer pairs with fewer separate edits. Count later edits by strictly newer committer time because tied timestamps give no order. Partial histories can miss a joint edit or hide the size of a bulk change. Joint edits alone cannot establish a dependency.

Group pairs of two Plugin files separately. A release can change a manifest and its bundled files together. File types alone cannot distinguish that case from changes spanning multiple plugins. Mixed pairs still connect a plugin file to the repository's own configuration.
