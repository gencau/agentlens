#include "references.h"
#include "code_evolution.h"   // scopeOf

#include <algorithm>
#include <cctype>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

std::string_view toString(ReferenceKind kind)
{
    switch (kind)
    {
        case ReferenceKind::Path:   return "path";
        case ReferenceKind::Import: return "import";
        case ReferenceKind::Link:   return "link";
        case ReferenceKind::Glob:   return "glob";
        case ReferenceKind::Pattern: return "pattern";
    }
    return "unknown";
}

std::string_view toString(ReferenceStatus status)
{
    switch (status)
    {
        case ReferenceStatus::Found:   return "found";
        case ReferenceStatus::Moved:   return "moved";
        case ReferenceStatus::Missing: return "missing";
        case ReferenceStatus::NoMatch: return "no_match";
        case ReferenceStatus::Unknown: return "unknown";
    }
    return "unknown";
}

// ---- Small text helpers ----------------------------------------------------------------

static bool startsWith(const std::string& text, const std::string& start)
{
    return text.compare(0, start.size(), start) == 0;
}

static bool endsWith(const std::string& text, const std::string& end)
{
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

static bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

static std::string lowercase(std::string text)
{
    for (char& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

static std::string trim(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return "";
    const auto last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

// Removes these characters from both ends: quotes around a pattern, punctuation after a word.
static std::string strip(const std::string& text, const std::string& front, const std::string& back)
{
    size_t first = 0;
    size_t last = text.size();
    while (first < last && front.find(text[first]) != std::string::npos)
        ++first;
    while (last > first && back.find(text[last - 1]) != std::string::npos)
        --last;
    return text.substr(first, last - first);
}

static std::vector<std::string> splitLines(const std::string& text)
{
    std::vector<std::string> lines;
    std::string line;
    for (char c : text)
    {
        if (c == '\n')
        {
            lines.push_back(line);
            line.clear();
        }
        else if (c != '\r')
            line += c;
    }
    lines.push_back(line);
    return lines;
}

// "src/api/client.ts" -> "client.ts", "src/" -> "src"
static std::string lastPart(std::string path)
{
    while (!path.empty() && path.back() == '/')
        path.pop_back();
    const auto slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// ---- Does a word name a file? -------------------------------------------------------------

// Technologies whose names look like files: "Node.js" is not a node.js file.
static const std::set<std::string> NOT_FILES = {
    "node.js", "vue.js", "next.js", "nuxt.js", "react.js", "express.js", "nest.js", "three.js",
    "d3.js", "chart.js", "socket.io", "angular.js", "ember.js", "alpine.js", "solid.js", "p5.js"
};

// Names used in examples: "src/foo/bar.py".
static const std::set<std::string> EXAMPLE_NAMES = {"foo", "bar", "baz", "qux"};

// Example paths: "path/to/file.ts", "<name>.md", "your-config.json",
// "src/foo/bar.py".
// This may need tweaking, as anything could be used as placeholder.
static bool isPlaceholder(const std::string& token)
{
    const std::string lower = lowercase(token);
    if (contains(lower, "path/to") || contains(lower, "<") || contains(lower, ">") ||
        contains(lower, "...") || contains(lower, "your-") || contains(lower, "your_") ||
        contains(lower, "xxx") || contains(lower, "{{"))
        return true;
    for (const auto& part : fs::path(lower))
    {
        if (EXAMPLE_NAMES.count(part.stem().string()) > 0)
            return true;
    }
    return false;
}

// "client.ts", ".env", ".cursorrules": a dot, then up to 12 letters or digits with at
// least one letter. "v1.2.3" has no extension.
static bool hasFileExtension(const std::string& name)
{
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || dot + 1 >= name.size())
        return false;
    const std::string extension = name.substr(dot + 1);
    if (extension.size() > 12)
        return false;
    bool letter = false;
    for (char c : extension)
    {
        if (!std::isalnum(static_cast<unsigned char>(c)))
            return false;
        if (std::isalpha(static_cast<unsigned char>(c)))
            letter = true;
    }
    return letter;
}

// Extensions of files people name on their own ("package.json", "Cargo.lock").
static const std::set<std::string> FILE_EXTENSIONS = {
    "md", "mdc", "mdx", "txt", "rst", "json", "jsonc", "json5", "yaml", "yml", "toml", "ini",
    "cfg", "conf", "xml", "csv", "lock", "ts", "tsx", "js", "jsx", "mjs", "cjs", "mts", "cts",
    "py", "pyi", "ipynb", "rb", "go", "rs", "java", "kt", "kts", "scala", "swift", "c", "h",
    "cc", "cpp", "cxx", "hpp", "hh", "cs", "php", "lua", "dart", "ex", "exs", "erl", "hs",
    "sh", "bash", "zsh", "ps1", "bat", "sql", "graphql", "gql", "proto", "html", "htm", "css",
    "scss", "sass", "less", "vue", "svelte", "astro", "png", "jpg", "jpeg", "gif", "svg", "ico",
    "webp", "pdf", "gradle", "sln", "csproj", "cmake", "mk", "tf", "nix", "zig", "tex"
};

// A file name alone: "package.json", ".cursorrules", ".env.local". Not "os.path", and not
// an extension alone (".ts").
static bool isFileName(const std::string& name)
{
    if (startsWith(name, ".env"))
        return true;
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || dot + 1 >= name.size())
        return false;
    const std::string extension = lowercase(name.substr(dot + 1));
    if (dot == 0)
        return FILE_EXTENSIONS.count(extension) == 0;   // a dotfile, unless it's ".ts"
    return FILE_EXTENSIONS.count(extension) > 0;
}

static bool isPathChar(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' ||
           c == '/' || c == '@' || c == '+';
}

static bool isGlobChar(char c)
{
    return isPathChar(c) || c == '*' || c == '?' || c == '{' || c == '}' || c == ',';
}

// Whether a word names a file or folder. In prose it needs a folder and an extension
// ("src/main.ts"); in inline code or a link, a file name alone ("package.json") or a
// folder ("src/components/") is enough.
static bool looksLikePath(const std::string& token, bool deliberate)
{
    if (token.empty() || token.size() > 200 || token == "/" || token == "." || token == "./" || token == "..")
        return false;
    if (contains(token, "://") || startsWith(token, "mailto:") || token[0] == '~' || token[0] == '#')
        return false;
    if (isPlaceholder(token))
        return false;
    for (char c : token)
    {
        if (!isPathChar(c))
            return false;
    }

    const std::string name = lastPart(token);
    if (NOT_FILES.count(lowercase(name)) > 0)
        return false;
    const bool hasFolder = contains(token, "/");
    if (!deliberate)
        return hasFolder && hasFileExtension(name);
    return hasFolder || isFileName(name);
}

// A glob in inline code: "src/**/*.ts", "*.{ts,tsx}". Not a package glob: "@next/swc-*".
static bool looksLikeGlob(const std::string& token)
{
    if (!contains(token, "*") || isPlaceholder(token) || startsWith(token, "@"))
        return false;
    for (char c : token)
    {
        if (!isGlobChar(c))
            return false;
    }
    return contains(token, "/") || contains(token, ".");
}

// ---- Finding references ---------------------------------------------------------------

namespace
{
// Collects references, each (kind, text) once.
struct Collector
{
    std::vector<Reference> references;
    std::set<std::string> seen;

    void add(ReferenceKind kind, const std::string& text, int line)
    {
        if (text.empty())
            return;
        const std::string key = std::string(toString(kind)) + ":" + text;
        if (seen.insert(key).second)
            references.push_back(Reference{text, kind, line});
    }
};
}

// "src/**/*.ts, test/**" or "['a', 'b']": commas inside {} belong to the pattern.
static std::vector<std::string> splitPatterns(const std::string& value)
{
    std::string text = trim(value);
    if (text.size() >= 2 && text.front() == '[' && text.back() == ']')
        text = text.substr(1, text.size() - 2);

    std::vector<std::string> patterns;
    std::string current;
    int depth = 0;
    for (char c : text)
    {
        if (c == '{')
            ++depth;
        else if (c == '}')
            --depth;
        if (c == ',' && depth == 0)
        {
            patterns.push_back(current);
            current.clear();
        }
        else
            current += c;
    }
    patterns.push_back(current);

    std::vector<std::string> cleaned;
    for (const std::string& pattern : patterns)
    {
        const std::string clean = strip(trim(pattern), "\"' ", "\"' ");
        if (!clean.empty())
            cleaned.push_back(clean);
    }
    return cleaned;
}

// The globs in a frontmatter block (between a first line "---" and the next "---").
// Returns the index of the first line after it, 0 if there is none.
static size_t readFrontmatter(const std::vector<std::string>& lines, Collector& found)
{
    if (lines.empty() || trim(lines[0]) != "---")
        return 0;
    size_t end = 1;
    while (end < lines.size() && trim(lines[end]) != "---")
        ++end;
    if (end == lines.size())
        return 0;   // never closed: not frontmatter

    for (size_t i = 1; i < end; ++i)
    {
        const std::string& line = lines[i];
        const auto colon = line.find(':');
        // Only top-level keys: "globs: ...", not "  - item".
        if (line.empty() || line[0] == ' ' || line[0] == '-' || colon == std::string::npos)
            continue;
        const std::string key = trim(line.substr(0, colon));
        if (key != "globs" && key != "paths" && key != "applyTo")
            continue;

        const std::string value = trim(line.substr(colon + 1));
        if (!value.empty())
        {
            for (const std::string& pattern : splitPatterns(value))
                found.add(ReferenceKind::Glob, pattern, static_cast<int>(i) + 1);
            continue;
        }
        // A YAML list on the next lines: "  - src/**/*.ts"
        for (size_t j = i + 1; j < end; ++j)
        {
            const std::string item = trim(lines[j]);
            if (!startsWith(item, "- "))
                break;
            found.add(ReferenceKind::Glob, strip(trim(item.substr(2)), "\"'", "\"'"), static_cast<int>(j) + 1);
        }
    }
    return end + 1;
}

// What follows "@" in an import names a file: "@AGENTS.md", "@./docs/x.md".
// "@types/node" is a package, "@username" a person.
static bool isImport(const std::string& path)
{
    return looksLikePath(path, true) &&
           (hasFileExtension(lastPart(path)) || startsWith(path, "./") || startsWith(path, "../"));
}

// Where the inline code spans of a line are: the positions of each pair of backticks.
static std::vector<std::pair<size_t, size_t>> codeSpans(const std::string& line)
{
    std::vector<std::pair<size_t, size_t>> spans;
    for (size_t open = line.find('`'); open != std::string::npos; open = line.find('`', open + 1))
    {
        const size_t close = line.find('`', open + 1);
        if (close == std::string::npos)
            break;
        spans.push_back({open, close});
        open = close;
    }
    return spans;
}

static bool insideAny(size_t position, const std::vector<std::pair<size_t, size_t>>& spans)
{
    for (const auto& [open, close] : spans)
    {
        if (position > open && position < close)
            return true;
    }
    return false;
}

// One line of prose: link targets first, then inline code, then the words left.
static void readLine(std::string line, int number, Collector& found)
{
    // Links: [text](target "title"), [text](<target>). The target only, without #anchor.
    // Links inside inline code are skipped. Each link is then blanked out, with its text
    // if the target is a path.
    const std::vector<std::pair<size_t, size_t>> spans = codeSpans(line);
    for (size_t open = line.find("]("); open != std::string::npos; open = line.find("](", open + 2))
    {
        if (insideAny(open, spans))
            continue;
        const size_t close = line.find(')', open + 2);
        if (close == std::string::npos)
            break;
        std::string target = trim(line.substr(open + 2, close - open - 2));
        target = target.substr(0, target.find(' '));             // drop a title
        target = strip(target, "<", ">");
        target = target.substr(0, target.find_first_of("#?"));   // drop an anchor or query

        size_t blankFrom = open;
        if (looksLikePath(target, true))
        {
            found.add(ReferenceKind::Link, target, number);
            const size_t label = line.rfind('[', open);
            if (label != std::string::npos)
                blankFrom = label;
        }
        line.replace(blankFrom, close - blankFrom + 1, close - blankFrom + 1, ' ');
    }

    // Inline code: `src/main.ts`. Blanked out afterwards so the words below skip it.
    for (size_t open = line.find('`'); open != std::string::npos; open = line.find('`', open + 1))
    {
        const size_t close = line.find('`', open + 1);
        if (close == std::string::npos)
            break;
        std::string code = trim(line.substr(open + 1, close - open - 1));
        if (looksLikeGlob(code))
            found.add(ReferenceKind::Pattern, strip(code, "", "/"), number);
        else if (startsWith(code, "@"))
        {
            if (isImport(code.substr(1)))
                found.add(ReferenceKind::Import, code.substr(1), number);
        }
        else if (looksLikePath(code, true))
            found.add(ReferenceKind::Path, code, number);
        line.replace(open, close - open + 1, close - open + 1, ' ');
        open = close;
    }

    // Words: "@docs/style.md" imports, and paths in the prose ("see src/main.ts.").
    size_t start = 0;
    while (start < line.size())
    {
        const size_t end = line.find_first_of(" \t", start);
        const std::string word = line.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? line.size() : end + 1;

        const std::string token = strip(word, "([{\"'*_", ")]}\"'*_,.;:!?");
        if (startsWith(token, "@"))
        {
            if (isImport(token.substr(1)))
                found.add(ReferenceKind::Import, token.substr(1), number);
        }
        else if (looksLikePath(token, false))
            found.add(ReferenceKind::Path, token, number);
    }
}

std::vector<Reference> findReferences(const std::string& text)
{
    const std::vector<std::string> lines = splitLines(text);
    Collector found;
    const size_t bodyStart = readFrontmatter(lines, found);

    bool inFence = false;
    for (size_t i = bodyStart; i < lines.size(); ++i)
    {
        const std::string trimmed = trim(lines[i]);
        if (startsWith(trimmed, "```") || startsWith(trimmed, "~~~"))
        {
            inFence = !inFence;
            continue;
        }
        if (!inFence)
            readLine(lines[i], static_cast<int>(i) + 1, found);
    }
    return found.references;
}

// ---- Globs ----------------------------------------------------------------------------

// "*.{ts,tsx}" -> "*.ts", "*.tsx"
static std::vector<std::string> expandBraces(const std::string& pattern)
{
    const auto open = pattern.find('{');
    const auto close = open == std::string::npos ? std::string::npos : pattern.find('}', open);
    if (close == std::string::npos)
        return {pattern};

    std::vector<std::string> patterns;
    const std::string inside = pattern.substr(open + 1, close - open - 1);
    size_t start = 0;
    while (true)
    {
        const auto comma = inside.find(',', start);
        const std::string word = inside.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        for (const std::string& rest : expandBraces(pattern.substr(close + 1)))
            patterns.push_back(pattern.substr(0, open) + word + rest);
        if (comma == std::string::npos)
            break;
        start = comma + 1;
    }
    return patterns;
}

// Matches pattern from position pi against path from position si.
static bool matchFrom(const std::string& pattern, size_t pi, const std::string& path, size_t si)
{
    while (pi < pattern.size())
    {
        if (pattern[pi] == '*' && pi + 1 < pattern.size() && pattern[pi + 1] == '*')
        {
            size_t next = pi + 2;
            if (next == pattern.size())
                return true;   // "**" at the end: everything below
            if (pattern[next] == '/')
            {
                // "**/": zero or more folders. Try here, and after every "/".
                ++next;
                for (size_t k = si; k <= path.size(); ++k)
                {
                    if ((k == si || path[k - 1] == '/') && matchFrom(pattern, next, path, k))
                        return true;
                }
                return false;
            }
            for (size_t k = si; k <= path.size(); ++k)   // "**x": anything, folders included
            {
                if (matchFrom(pattern, next, path, k))
                    return true;
            }
            return false;
        }
        if (pattern[pi] == '*')
        {
            // Any characters, but within one folder name.
            for (size_t k = si; k <= path.size(); ++k)
            {
                if (matchFrom(pattern, pi + 1, path, k))
                    return true;
                if (k < path.size() && path[k] == '/')
                    break;
            }
            return false;
        }
        if (si >= path.size())
            return false;
        if (pattern[pi] == '?')
        {
            if (path[si] == '/')
                return false;
        }
        else if (pattern[pi] != path[si])
            return false;
        ++pi;
        ++si;
    }
    return si == path.size();
}

bool matchesGlob(const std::string& pattern, const std::string& path)
{
    for (const std::string& expanded : expandBraces(pattern))
    {
        if (matchFrom(expanded, 0, path, 0))
            return true;
    }
    return false;
}

// ---- Checking against the repository ----------------------------------------------------

RepoTree::RepoTree(const std::vector<std::string>& paths)
{
    for (const std::string& path : paths)
    {
        files.insert(path);
        byName[lastPart(path)].push_back(path);
        // Every folder above it: "a/b/c.ts" -> "a", "a/b"
        for (auto slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1))
            folders.insert(path.substr(0, slash));
    }
}

// Folders and files git usually ignores, so never in the tree.
static const std::set<std::string> UNTRACKED = {
    "node_modules", "dist", "build", "out", "target", "coverage", ".venv", "venv", "__pycache__",
    ".next", ".nuxt", ".cache", ".turbo", "tmp", ".git"
};

static bool usuallyUntracked(const std::string& path)
{
    for (const auto& part : fs::path(path))
    {
        if (UNTRACKED.count(part.string()) > 0)
            return true;
    }
    return startsWith(lastPart(path), ".env");
}

// The repo paths a written path could name: from the configuration file's folder, from the
// folder it applies to, then from the root ("/src/x.ts" means the root). Paths that leave
// the repository are left out.
static std::vector<std::string> candidatePaths(const std::string& written, const fs::path& configPath)
{
    std::string path = written;
    std::vector<fs::path> bases = {configPath.parent_path(), scopeOf(configPath), fs::path()};
    if (startsWith(path, "/"))
    {
        path = path.substr(1);
        bases = {fs::path()};
    }

    std::vector<std::string> candidates;
    for (const fs::path& base : bases)
    {
        std::string candidate = (base / path).lexically_normal().generic_string();
        while (!candidate.empty() && candidate.back() == '/')
            candidate.pop_back();
        if (candidate.empty() || candidate == "." || startsWith(candidate, ".."))
            continue;
        if (std::find(candidates.begin(), candidates.end(), candidate) == candidates.end())
            candidates.push_back(candidate);
    }
    return candidates;
}

// The first file, then folder, the pattern matches, "" if none.
static std::string firstMatch(const std::string& pattern, const RepoTree& tree)
{
    for (const std::string& file : tree.files)
    {
        if (matchesGlob(pattern, file))
            return file;
    }
    for (const std::string& folder : tree.folders)
    {
        if (matchesGlob(pattern, folder))
            return folder;
    }
    return "";
}

// A glob matches when a file or folder does, from the configuration file's folder, from the
// folder it applies to, then from the root. A pattern without "/" matches names at any
// depth, like ".gitignore" does.
static CheckedReference checkGlob(CheckedReference checked, const fs::path& configPath, const RepoTree& tree)
{
    std::string pattern = checked.reference.text;
    if (startsWith(pattern, "./"))
        pattern = pattern.substr(2);
    else if (startsWith(pattern, "/"))
        pattern = pattern.substr(1);
    if (!contains(pattern, "/"))
        pattern = "**/" + pattern;

    std::vector<std::string> bases = {configPath.parent_path().generic_string(),
                                      scopeOf(configPath).generic_string(), ""};
    std::vector<std::string> patterns;
    for (const std::string& base : bases)
    {
        const std::string full = base.empty() ? pattern : base + "/" + pattern;
        if (std::find(patterns.begin(), patterns.end(), full) == patterns.end())
            patterns.push_back(full);
    }

    for (const std::string& full : patterns)
    {
        const std::string match = firstMatch(full, tree);
        if (!match.empty())
        {
            checked.status = ReferenceStatus::Found;
            checked.found = match;
            return checked;
        }
    }

    // No match: NoMatch, except a pattern in the text that doesn't start in a folder of
    // this repository, which stays Unknown.
    if (checked.reference.kind == ReferenceKind::Pattern)
    {
        const auto slash = pattern.find('/');
        const std::string firstFolder = pattern.substr(0, slash);
        if (contains(firstFolder, "*") || tree.folders.count(firstFolder) == 0)
            return checked;   // Unknown
    }
    checked.status = ReferenceStatus::NoMatch;
    return checked;
}

// A path written from some folder of the repository, like "vs/base/common/actions.ts" for
// "src/vs/base/common/actions.ts": the repo path it ends, "" if none. A path starting with
// "../" is from a folder the text talks about: what follows the "../" must end a repo path.
static std::string findBySuffix(const std::string& written, const RepoTree& tree)
{
    std::string path = strip(written, "/", "/");
    while (startsWith(path, "./") || startsWith(path, "../"))
        path = path.substr(path.find('/') + 1);
    if (path.empty() || contains(path, ".."))
        return "";

    const std::string ending = "/" + path;
    auto sameName = tree.byName.find(lastPart(path));
    if (sameName != tree.byName.end())
    {
        for (const std::string& file : sameName->second)
        {
            if (endsWith(file, ending))
                return file;
        }
    }
    for (const std::string& folder : tree.folders)
    {
        if (endsWith(folder, ending))
            return folder;
    }
    return "";
}

CheckedReference checkReference(const Reference& reference, const fs::path& configPath, const RepoTree& tree)
{
    CheckedReference checked;
    checked.reference = reference;
    if (reference.kind == ReferenceKind::Glob || reference.kind == ReferenceKind::Pattern)
        return checkGlob(checked, configPath, tree);

    const std::vector<std::string> candidates = candidatePaths(reference.text, configPath);
    if (candidates.empty())
        return checked;   // Unknown: outside the repository

    for (const std::string& candidate : candidates)
    {
        if (tree.files.count(candidate) > 0 || tree.folders.count(candidate) > 0)
        {
            checked.status = ReferenceStatus::Found;
            checked.found = candidate;
            return checked;
        }
    }

    // A name alone names that file ("package.json") or folder ("components/") wherever it
    // is. If it is nowhere, it stays Unknown.
    const std::string name = lastPart(reference.text);
    const bool hasFolder = contains(strip(reference.text, "", "/"), "/");
    auto sameName = tree.byName.find(name);
    if (!hasFolder)
    {
        if (sameName != tree.byName.end())
            checked.found = sameName->second.front();
        else if (endsWith(reference.text, "/"))
            checked.found = findBySuffix(reference.text, tree);
        if (!checked.found.empty())
            checked.status = ReferenceStatus::Found;
        return checked;
    }

    const std::string bySuffix = findBySuffix(reference.text, tree);
    if (!bySuffix.empty())
    {
        checked.status = ReferenceStatus::Found;
        checked.found = bySuffix;
        return checked;
    }

    // "./client.js" in TypeScript code names the file "client.ts".
    if (endsWith(reference.text, ".js"))
    {
        const std::string stem = reference.text.substr(0, reference.text.size() - 3);
        for (const std::string& extension : {".ts", ".tsx"})
        {
            const CheckedReference source = checkReference(Reference{stem + extension, reference.kind, reference.line},
                                                           configPath, tree);
            if (source.status == ReferenceStatus::Found)
            {
                checked.status = ReferenceStatus::Found;
                checked.found = source.found;
                return checked;
            }
        }
    }

    for (const std::string& candidate : candidates)
    {
        if (usuallyUntracked(candidate))
            return checked;   // Unknown: git ignores it, so it's never in the tree
    }

    const bool isFile = hasFileExtension(name);
    if (!isFile)
    {
        // A folder-like path ("src/lib") is only missing if it ends with "/" or its first
        // folder exists; otherwise it stays Unknown.
        const std::string& fromRoot = candidates.back();
        const std::string firstFolder = fromRoot.substr(0, fromRoot.find('/'));
        if (!endsWith(reference.text, "/") && tree.folders.count(firstFolder) == 0)
            return checked;   // Unknown
    }

    // Moved: a file with the same name is somewhere else (only for names used one to three
    // times).
    checked.lookedFor = candidates;
    if (isFile && sameName != tree.byName.end() && sameName->second.size() <= 3)
    {
        checked.status = ReferenceStatus::Moved;
        checked.movedTo = sameName->second;
        return checked;
    }
    checked.status = ReferenceStatus::Missing;
    return checked;
}

void to_json(nlohmann::json& j, const CheckedReference& checked)
{
    nlohmann::json broken = nullptr;
    if (checked.breakage)
    {
        broken = {
            {"path", checked.breakage->path},
            {"sha", checked.breakage->sha},
            {"date", checked.breakage->date},
            {"renamed_to", checked.breakage->renamedTo}
        };
    }

    j = nlohmann::json{
        {"text", checked.reference.text},
        {"kind", std::string(toString(checked.reference.kind))},
        {"line", checked.reference.line},
        {"status", std::string(toString(checked.status))},
        {"found", checked.found},
        {"looked_for", checked.lookedFor},
        {"moved_to", checked.movedTo},
        {"broken", broken},
        {"history_checked", checked.historyChecked}
    };
}
