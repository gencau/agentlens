# structure (structure.h, structure.cpp)

`Structural` computes size statistics (total, mean, median, min, max) and location statistics (top-level vs nested, maximum folder depth) for a `ConfigFileCollection`. It computes them over all files and again per `ConfigType`.

## Design

- **Symlinks are left out of the size statistics** (`computeSizes`). A link's recorded size is only the length of the path it points to (see `config_files.md`), which would distort the sizes. Symlinks still count in the location statistics.

## Gotchas

- In `computeLocations`, the parent path is stored in a named variable before `parent.begin()` and `parent.end()` are used. Both iterators must come from the same `path` object. Calling `file.getPath().parent_path()` twice would create two temporaries, and comparing iterators from different objects is undefined behaviour.
