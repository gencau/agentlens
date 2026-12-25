# introductions (introductions.h, introductions.cpp)

Finds when each configuration type (`ConfigType`) first appeared on the branch: the oldest known commit of any of its files. It only reads the per-file histories already fetched into the `CommitCollection`.

## Design

- **Current files at their current path only.** The histories come from GitHub's commits-by-path listing, which doesn't follow renames, and files deleted since are not in the collection. A type can therefore be older than the date reported.
- **`complete`** is false when any of the type's files has no fetched history or a cut-off one: the type may have appeared before the reported date.
- **Ordering.** A `std::map` keyed by `ConfigType` collects types in enum order; `std::stable_sort` by date then keeps that order for types introduced by the same commit.
- **Dates are compared as strings.** ISO 8601 dates in the same format sort correctly as strings.
- Types whose files have no commits at all are left out of the result.

## Gotchas

- Commits in `FileCommits` are newest first; the code takes `commits.back()` as the oldest.
