#include "../analytics/references.h"

#include <gtest/gtest.h>

namespace
{
// The references' texts, in order, to compare in one line.
std::vector<std::string> texts(const std::vector<Reference>& references)
{
    std::vector<std::string> result;
    for (const Reference& reference : references)
        result.push_back(reference.text);
    return result;
}

const Reference* findText(const std::vector<Reference>& references, const std::string& text)
{
    for (const Reference& reference : references)
    {
        if (reference.text == text)
            return &reference;
    }
    return nullptr;
}

const RepoTree TREE({
    "CLAUDE.md",
    "package.json",
    "docs/style.md",
    "src/main.ts",
    "src/api/client.ts",
    "src/components/Button.tsx",
    "web/AGENTS.md",
    "web/app.js",
    "lib/helpers/format.ts",
});

CheckedReference check(const std::string& text, ReferenceKind kind, const std::string& configPath = "CLAUDE.md")
{
    return checkReference(Reference{text, kind, 1}, configPath, TREE);
}
}

TEST(ReferencesTest, FindsPathsInInlineCode)
{
    const auto found = findReferences("Run `npm test`. The client is in `src/api/client.ts`, see `package.json`.\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/api/client.ts", "package.json"}));
    EXPECT_EQ(found[0].kind, ReferenceKind::Path);
    EXPECT_EQ(found[0].line, 1);
}

TEST(ReferencesTest, FindsPathsInProseOnlyWithAFolderAndAnExtension)
{
    const auto found = findReferences("Start in src/main.ts. Uses Node.js and README.md, and/or v1.2.3.\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/main.ts"}));
}

TEST(ReferencesTest, FindsLinksWithoutAnchors)
{
    const auto found = findReferences("See [style](docs/style.md#naming) and [site](https://example.com).\n");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].text, "docs/style.md");
    EXPECT_EQ(found[0].kind, ReferenceKind::Link);
}

// A link's text often repeats its target in another form: one file, so one reference.
TEST(ReferencesTest, LinkTextIsNotASecondReference)
{
    const auto found = findReferences(
        "[docs/recipes/backup.md](../../../docs/recipes/backup.md)\n"
        "[`src/api.ts`](../src/api.ts)\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"../../../docs/recipes/backup.md", "../src/api.ts"}));
}

// A link to a web page doesn't hide a path its text names, and a link inside inline code
// is an example.
TEST(ReferencesTest, LinkTextIsReadWhenTheTargetIsNotAPath)
{
    const auto found = findReferences(
        "[src/main.ts](https://example.com/main) and `[a](docs/example.md)`\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/main.ts"}));
}

TEST(ReferencesTest, FindsImportsButNotPackages)
{
    const auto found = findReferences("@AGENTS.md\nInstall @types/node first.\nAlso @./docs/style.md\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"AGENTS.md", "./docs/style.md"}));
    EXPECT_EQ(found[0].kind, ReferenceKind::Import);
    EXPECT_EQ(found[1].line, 3);
}

TEST(ReferencesTest, SkipsFencedCodeBlocks)
{
    const auto found = findReferences("```\ncat src/example.ts\n```\nReal: src/main.ts\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/main.ts"}));
    EXPECT_EQ(found[0].line, 4);
}

TEST(ReferencesTest, SkipsPlaceholdersAndUrls)
{
    const auto found = findReferences("Put it in `path/to/file.ts` or `<name>.md`, not https://x.io/a/b.js\n");
    EXPECT_TRUE(found.empty());
}

TEST(ReferencesTest, EachReferenceOnceAtItsFirstLine)
{
    const auto found = findReferences("Edit `src/main.ts`.\nThen `src/main.ts` again.\n");
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].line, 1);
}

TEST(ReferencesTest, ReadsFrontmatterGlobsInline)
{
    const auto found = findReferences("---\ndescription: x\nglobs: src/**/*.ts, *.{js,jsx}\n---\nBody\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/**/*.ts", "*.{js,jsx}"}));
    EXPECT_EQ(found[0].kind, ReferenceKind::Glob);
    EXPECT_EQ(found[0].line, 3);
}

TEST(ReferencesTest, ReadsFrontmatterGlobsAsAList)
{
    const auto found = findReferences("---\npaths:\n  - \"src/api/**\"\n  - lib/**/*.ts\n---\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"src/api/**", "lib/**/*.ts"}));
}

TEST(ReferencesTest, GlobsInInlineCodeArePatterns)
{
    const auto found = findReferences("Tests match `src/**/*.test.ts`.\n");
    const Reference* glob = findText(found, "src/**/*.test.ts");
    ASSERT_NE(glob, nullptr);
    EXPECT_EQ(glob->kind, ReferenceKind::Pattern);
}

TEST(ReferencesTest, SkipsCodeNamesAndExtensionsAlone)
{
    const auto found = findReferences("Use `os.path`, `it.skip` and `process.env`. Files: `.ts`, `.svg`.\n"
                                      "But `.cursorrules`, `.env.local` and `Cargo.lock` are files.\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{".cursorrules", ".env.local", "Cargo.lock"}));
}

TEST(ReferencesTest, PackagesAreNotImports)
{
    const auto found = findReferences("Install `@types/node`, `@next/swc-*` and @scope/pkg, read `@docs/style.md`.\n");
    EXPECT_EQ(texts(found), (std::vector<std::string>{"docs/style.md"}));
}

TEST(ReferencesTest, GlobMatching)
{
    EXPECT_TRUE(matchesGlob("src/*.ts", "src/main.ts"));
    EXPECT_FALSE(matchesGlob("src/*.ts", "src/api/client.ts"));     // "*" stays in one folder
    EXPECT_TRUE(matchesGlob("src/**/*.ts", "src/main.ts"));         // "**/" can be no folder
    EXPECT_TRUE(matchesGlob("src/**/*.ts", "src/api/client.ts"));
    EXPECT_TRUE(matchesGlob("src/**", "src/api/client.ts"));
    EXPECT_TRUE(matchesGlob("**/*.{ts,tsx}", "src/components/Button.tsx"));
    EXPECT_TRUE(matchesGlob("src/ma?n.ts", "src/main.ts"));
    EXPECT_FALSE(matchesGlob("src/**/*.js", "src/main.ts"));
}

TEST(ReferencesTest, FoundFromTheFileFolderOrTheRoot)
{
    EXPECT_EQ(check("app.js", ReferenceKind::Path, "web/AGENTS.md").found, "web/app.js");
    EXPECT_EQ(check("./app.js", ReferenceKind::Path, "web/AGENTS.md").found, "web/app.js");
    EXPECT_EQ(check("src/main.ts", ReferenceKind::Path, "web/AGENTS.md").found, "src/main.ts");
    EXPECT_EQ(check("../src/main.ts", ReferenceKind::Path, "web/AGENTS.md").found, "src/main.ts");
    EXPECT_EQ(check("/docs/style.md", ReferenceKind::Path).found, "docs/style.md");
    EXPECT_EQ(check("src/components/", ReferenceKind::Path).status, ReferenceStatus::Found);
}

TEST(ReferencesTest, FileNameAloneIsFoundAnywhere)
{
    const auto checked = check("client.ts", ReferenceKind::Path);
    EXPECT_EQ(checked.status, ReferenceStatus::Found);
    EXPECT_EQ(checked.found, "src/api/client.ts");
}

TEST(ReferencesTest, FoundWhenItEndsARepoPath)
{
    // Written from "src/": "api/client.ts" for "src/api/client.ts".
    EXPECT_EQ(check("api/client.ts", ReferenceKind::Path).found, "src/api/client.ts");
    EXPECT_EQ(check("helpers/", ReferenceKind::Path).found, "lib/helpers");
    EXPECT_EQ(check("../../api/client.ts", ReferenceKind::Path, ".github/instructions/api.instructions.md").found,
              "src/api/client.ts");
}

TEST(ReferencesTest, JsNamesTheTypeScriptSource)
{
    EXPECT_EQ(check("src/api/client.js", ReferenceKind::Path).found, "src/api/client.ts");
    EXPECT_EQ(check("components/Button.js", ReferenceKind::Path).found, "src/components/Button.tsx");
}

TEST(ReferencesTest, SkipsExamplePaths)
{
    EXPECT_TRUE(findReferences("Tests go in `tests/foo/test_bar.py` for `src/foo/bar.py`.\n").empty());
}

TEST(ReferencesTest, MovedOnlyForRareNames)
{
    // AGENTS.md is in two places, fine; a fourth "index.ts" would not be.
    const RepoTree tree({"a/index.ts", "b/index.ts", "c/index.ts", "d/index.ts", "src/x.ts"});
    const auto checked = checkReference(Reference{"src/old/index.ts", ReferenceKind::Path, 1}, "CLAUDE.md", tree);
    EXPECT_EQ(checked.status, ReferenceStatus::Missing);
    EXPECT_TRUE(checked.movedTo.empty());
}

TEST(ReferencesTest, MovedWhenTheNameExistsElsewhere)
{
    const auto checked = check("src/utils/format.ts", ReferenceKind::Path);
    EXPECT_EQ(checked.status, ReferenceStatus::Moved);
    EXPECT_EQ(checked.movedTo, (std::vector<std::string>{"lib/helpers/format.ts"}));
    EXPECT_EQ(checked.lookedFor, (std::vector<std::string>{"src/utils/format.ts"}));
}

TEST(ReferencesTest, MissingWhenNothingHasThatName)
{
    EXPECT_EQ(check("src/old/legacy.ts", ReferenceKind::Path).status, ReferenceStatus::Missing);
    EXPECT_EQ(check("src/hooks/", ReferenceKind::Path).status, ReferenceStatus::Missing);
}

TEST(ReferencesTest, UnknownWhenItCannotBeTold)
{
    EXPECT_EQ(check("../outside.md", ReferenceKind::Path).status, ReferenceStatus::Unknown);
    EXPECT_EQ(check("config/.env.local", ReferenceKind::Path).status, ReferenceStatus::Unknown);
    EXPECT_EQ(check("dist/bundle.js", ReferenceKind::Path).status, ReferenceStatus::Unknown);
    EXPECT_EQ(check("owner/repo", ReferenceKind::Path).status, ReferenceStatus::Unknown);
    EXPECT_EQ(check("state.json", ReferenceKind::Path).status, ReferenceStatus::Unknown);   // made by a tool?
}

TEST(ReferencesTest, GlobsMatchFromTheScopeOrTheRoot)
{
    EXPECT_EQ(check("*.js", ReferenceKind::Glob, "web/AGENTS.md").found, "web/app.js");
    EXPECT_EQ(check("src/**/*.tsx", ReferenceKind::Glob).status, ReferenceStatus::Found);
    EXPECT_EQ(check("**/*.py", ReferenceKind::Glob).status, ReferenceStatus::NoMatch);
    EXPECT_EQ(check("src/*", ReferenceKind::Glob).found, "src/main.ts");
    EXPECT_EQ(check("lib/*", ReferenceKind::Glob).found, "lib/helpers");    // a folder
}

TEST(ReferencesTest, PatternsInTheTextOnlyCountInRepoFolders)
{
    EXPECT_EQ(check("src/**/*.py", ReferenceKind::Pattern).status, ReferenceStatus::NoMatch);
    EXPECT_EQ(check("out-build/**", ReferenceKind::Pattern).status, ReferenceStatus::Unknown);
    EXPECT_EQ(check("*.js.map", ReferenceKind::Pattern).status, ReferenceStatus::Unknown);
}

TEST(ReferencesTest, JsonHasTheBreakageWhenKnown)
{
    CheckedReference checked = check("src/old/legacy.ts", ReferenceKind::Path);
    checked.breakage = Breakage{"src/old/legacy.ts", "abc", "2025-05-01T00:00:00Z", ""};
    const nlohmann::json j = checked;
    EXPECT_EQ(j["status"], "missing");
    EXPECT_EQ(j["kind"], "path");
    EXPECT_EQ(j["broken"]["sha"], "abc");

    const nlohmann::json found = check("src/main.ts", ReferenceKind::Path);
    EXPECT_TRUE(found["broken"].is_null());
}
