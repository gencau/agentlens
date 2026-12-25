# config_files (config_files.h, config_files.cpp)

`ConfigFile` describes one agent configuration file: its path, type, size, symlink info, agents and blob sha. `ConfigFileCollection` is a set of these files sorted by path. `findConfigs` builds a collection from a local folder, and `to_json` / `from_json` convert it to and from the JSON stored in snapshots. Classification itself is done in `config_types`.

## Design

- **`findConfigs` lists every file before classifying any of them.** Finding plugins needs the whole list of paths (see `config_types.md`), so classification can't happen one file at a time during the directory walk.
- **Symlinks** (`findConfigs`). `is_regular_file()` follows links, so a link that points to a file is kept as a file and flagged with `symlink`. Its size is the length of the target path, not the size of the target's content. That is what GitHub reports for a symlink blob, so local and GitHub analyses agree. `symlinkTarget` holds the target as it is written in the link, for example `../AGENTS.md`.
- **`blobSha`** is git's id for the file's content. It is "" when unknown, for example in a local folder scanned by `findConfigs`.
- **`from_json` accepts older snapshots.** Fields were added over time, so a missing field falls back to a default instead of failing:
  - `symlink`: missing in snapshots saved before symlinks were detected. It reads as false.
  - `written_for` / `read_by`: missing in snapshots saved before agents were tracked. They read as no agents.
  - `blob_sha`: missing in snapshots saved before blob shas were kept. It reads as "".
  - `symlink_target`: same idea. It reads as "".

  A field that is present but has the wrong type, or holds an unknown agent name, makes the whole parse fail (`nullopt`).

## Gotchas

- New fields in `to_json` need a matching optional read in `from_json`. Otherwise snapshots saved before the change can no longer be loaded.
