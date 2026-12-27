# references (references.h, references.cpp)

Finds the paths, `@` imports, Markdown links and globs a configuration file mentions and checks each one against the repository's file tree. A reference to a file that is gone is a strong sign the configuration fell behind the code. This module only works on the text and the current tree; `handlers/references_handler.cpp` then searches the commit history of Moved/Missing references to fill `CheckedReference::breakage` and `historyChecked`.

## Design

### Finding references (`findReferences`)

- **Fenced code blocks are skipped**: the paths in them are often examples.
- **Frontmatter globs** (`readFrontmatter`) come from the top-level keys `globs` (Cursor), `paths` (Claude) and `applyTo` (Copilot), written inline or as a YAML list. A `---` block that is never closed is not frontmatter.
- **Order of work in `readLine`**: links first, then inline code, then the remaining words. Each step blanks out what it consumed so the later steps don't read it again.
- **Links**: a link written inside inline code is an example, so it is skipped. When the target is a path, the link text is blanked too, because "[docs/a.md](../../docs/a.md)" names one file, not two. When the target is a web page, the text is still read, since it may name a repository file.
- **Prose is stricter than code** (`looksLikePath`, `deliberate`): a word in prose needs a folder and an extension ("src/main.ts"), while in inline code or a link a file name alone ("package.json") or a folder ("src/components/") is enough, because the author marked it as a name.
- **`FILE_EXTENSIONS`** limits which bare names count as files: a name alone with another extension is more likely code ("os.path", "it.skip", "process.env").
- **`hasFileExtension`** requires 1 to 12 letters/digits with at least one letter, so version numbers like "v1.2.3" are not files.
  - The cap of 12 keeps code out: a long part after the dot is a method or property name ("src/api.getUserPermissions"), not an extension. Real extensions are short ("md", "json", "properties"), and 12 still fits the longest common dotfile names, where the whole name counts as the extension (".editorconfig", ".dockerignore").
  - Longer dotfile names (".gitattributes", ".prettierignore") are missed, but only when written in plain prose with a folder in front. Inline code and links use `isFileName`, which has no cap, and config files usually put file names there. Too rare to loosen the rule for.
- **`NOT_FILES`** lists technologies whose names look like files ("Node.js", "socket.io").
- **`isPlaceholder`** rejects example paths ("path/to/...", "<name>", "your-config.json", "xxx", "{{...}}", and any part named foo/bar/baz/qux).
- **`isImport`**: after "@", only something that looks like a file (has an extension or starts with "./" or "../") is an import; "@types/node" is a package and "@username" a person. `looksLikeGlob` rejects "@..." for the same reason ("@next/swc-*").

### Checking references (`checkReference`)

- **Where a relative path is tried** (`candidatePaths`): from the config file's folder, from the folder it applies to (`scopeOf` in code_evolution), then from the root. A leading "/" means the root only. Paths that leave the repository are Unknown.
- **Suffix match** (`findBySuffix`): paths are often written from some folder of the repo, e.g. "vs/base/common/actions.ts" for "src/vs/base/common/actions.ts". A path starting with "../" refers to a folder the text talks about, so what follows the "../" must end a repo path.
- **A name alone** ("package.json", "components/") is found wherever it is. If it is nowhere it is often a file the build or a tool creates ("state.json"), so it is Unknown rather than Missing.
- **".js" -> ".ts"/".tsx"**: TypeScript code imports "./client.js" for the file "client.ts".
- **`UNTRACKED`** (node_modules, dist, build, .venv, .env*, ...): git usually ignores these, so they are never in the tree but are fine to mention; they are Unknown.
- **Folder-like paths** ("src/lib") are only Missing if they look like part of this repository: they end with "/" or their first folder exists. Otherwise they may be anything with a slash ("owner/repo", "and/or").
- **Moved** only when the file name is used one to three times in the repo: another "README.md" or "index.ts" elsewhere says nothing about where the file went.
- **Never on the branch -> Unknown**: after the history search, a Moved/Missing path that was never on the branch is in another project or made by the build, so nothing broke.

### Globs (`checkGlob`, `matchesGlob`)

- A glob is tried from the same three bases as a path. A pattern without "/" matches names at any depth (it gets a "**/" prefix), like `.gitignore` patterns.
- A frontmatter glob that matches nothing is a rule that never applies: NoMatch. A pattern written in the text only counts as NoMatch if its first folder exists in this repository; otherwise ("out-build/**", "*.js.map") it usually names build output and stays Unknown.
- `matchesGlob` supports "*" (within one folder name), "**" (any number of folders), "?" (one character, not "/") and "{a,b}" (expanded by `expandBraces`). `firstMatch` tries files before folders.

## Gotchas

- `Collector` keys references by kind and text, so the same text as a Path and as a Link is reported twice, but a repeat of the same kind is not.
- Fence detection in `findReferences` is a simple toggle on lines starting with ``` or ~~~; it does not match fence lengths like topics.cpp's `findHeadings` does.
- `references.cpp` includes code_evolution.h only for `scopeOf`; changing how scopes are computed changes where references are looked up.
