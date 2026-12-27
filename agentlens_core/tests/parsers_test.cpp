#include "../parsers/config_data.h"
#include "../parsers/frontmatter.h"
#include "../parsers/json_parser.h"
#include "../parsers/starlark_parser.h"
#include "../parsers/toml_parser.h"
#include "../parsers/yaml_parser.h"

#include <gtest/gtest.h>

using nlohmann::json;

// ---- YAML ----

TEST(ParsersTest, YamlPlainScalarsFollowTheCoreSchema)
{
    EXPECT_TRUE(yamlScalar("").is_null());
    EXPECT_TRUE(yamlScalar("~").is_null());
    EXPECT_EQ(yamlScalar("true"), true);
    EXPECT_EQ(yamlScalar("FALSE"), false);
    EXPECT_EQ(yamlScalar("42"), 42);
    EXPECT_EQ(yamlScalar("-7"), -7);
    EXPECT_EQ(yamlScalar("0x1F"), 31);
    EXPECT_EQ(yamlScalar("0o17"), 15);
    EXPECT_EQ(yamlScalar("1.5"), 1.5);
    EXPECT_EQ(yamlScalar("yes"), "yes");     // YAML 1.1's booleans are strings in 1.2
    EXPECT_EQ(yamlScalar(".inf"), ".inf");   // JSON has no infinity
    EXPECT_EQ(yamlScalar("99999999999999999999"), "99999999999999999999");   // too big for 64 bits
    EXPECT_EQ(yamlScalar("src/**/*.ts"), "src/**/*.ts");
}

// A very long value isn't matched against the number patterns at all: std::regex is
// recursive and could use up the stack.
TEST(ParsersTest, YamlVeryLongValuesStayText)
{
    const std::string digits(500000, '7');
    EXPECT_EQ(yamlScalar(digits), digits);
    EXPECT_EQ(yamlScalar("0x" + std::string(100, 'f')), "0x" + std::string(100, 'f'));

    const std::optional<json> parsed = parseYaml("count: " + digits + "\n");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ((*parsed)["count"], digits);
}

TEST(ParsersTest, YamlMapsListsAndQuotedValues)
{
    const std::optional<json> parsed = parseYaml(
        "name: review\n"
        "tools: [Read, Grep]\n"
        "skills:\n"
        "  - pdf\n"
        "  - docx\n"
        "version: \"1.10\"\n"
        "description: >\n"
        "  Reviews a pull request\n"
        "  and comments on it.\n"
        "metadata:\n"
        "  owner: docs\n");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, json::parse(R"({
        "name": "review", "tools": ["Read", "Grep"], "skills": ["pdf", "docx"],
        "version": "1.10", "description": "Reviews a pull request and comments on it.\n",
        "metadata": {"owner": "docs"}
    })"));
}

TEST(ParsersTest, InvalidYamlIsNullopt)
{
    EXPECT_FALSE(parseYaml("globs: *.ts\n").has_value());   // "*" starts an alias
    EXPECT_FALSE(parseYaml("key: [unclosed\n").has_value());
}

// An alias repeats its anchor: ten levels of ten aliases each is 10^10 values.
TEST(ParsersTest, YamlThatExpandsTooMuchIsNullopt)
{
    std::string text = "a0: &a0 [x, x, x, x, x, x, x, x, x, x]\n";
    for (int i = 1; i <= 10; ++i)
    {
        const std::string previous = "*a" + std::to_string(i - 1);
        text += "a" + std::to_string(i) + ": &a" + std::to_string(i) + " [";
        for (int j = 0; j < 10; ++j)
            text += previous + (j < 9 ? ", " : "");
        text += "]\n";
    }
    EXPECT_FALSE(parseYaml(text).has_value());
}

// ---- TOML ----

TEST(ParsersTest, TomlTablesArraysAndValues)
{
    const std::optional<json> parsed = parseToml(
        "model = \"o3\"\n"
        "approvals = false\n"
        "retries = 3\n"
        "released = 1979-05-27\n"
        "[mcp_servers.docs]\n"
        "command = \"npx\"\n"
        "args = [\"-y\", \"docs-server\"]\n"
        "[[rules]]\n"
        "prompt = \"\"\"\n"
        "Review the diff.\n"
        "\"\"\"\n");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, json::parse(R"({
        "model": "o3", "approvals": false, "retries": 3, "released": "1979-05-27",
        "mcp_servers": {"docs": {"command": "npx", "args": ["-y", "docs-server"]}},
        "rules": [{"prompt": "Review the diff.\n"}]
    })"));
}

TEST(ParsersTest, InvalidTomlIsNullopt)
{
    EXPECT_FALSE(parseToml("model = \n").has_value());
    EXPECT_FALSE(parseToml("[a]\nx = 1\n[a]\nx = 2\n").has_value());   // table defined twice
}

// ---- JSON ----

TEST(ParsersTest, JsonAllowsCommentsAndTrailingCommas)
{
    const std::optional<json> parsed = parseJson(
        "{\n"
        "  // the servers\n"
        "  \"servers\": {\"docs\": {\"url\": \"https://example.com/a,]\"},},\n"
        "  \"args\": [1, 2, /* more later */],\n"
        "}\n");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, json::parse(R"({"servers": {"docs": {"url": "https://example.com/a,]"}}, "args": [1, 2]})"));
    EXPECT_FALSE(parseJson("{\"a\": }").has_value());
}

// ---- Frontmatter ----

TEST(ParsersTest, FrontmatterFieldsAndBody)
{
    const Frontmatter skill = readFrontmatter("---\nname: pdf\ndescription: Reads PDF files\n---\n# PDF\nSteps.");
    EXPECT_TRUE(skill.present);
    EXPECT_TRUE(skill.strictYaml);
    EXPECT_EQ(skill.fields, json::parse(R"({"name": "pdf", "description": "Reads PDF files"})"));
    EXPECT_EQ(skill.body, "# PDF\nSteps.");

    // Windows line ends and a byte order mark.
    const Frontmatter windows = readFrontmatter("\xEF\xBB\xBF---\r\nmodel: sonnet\r\n---\r\nText");
    EXPECT_TRUE(windows.present);
    EXPECT_EQ(windows.fields, json::parse(R"({"model": "sonnet"})"));
    EXPECT_EQ(windows.body, "Text");

    const Frontmatter empty = readFrontmatter("---\n---\nText");
    EXPECT_TRUE(empty.present);
    EXPECT_TRUE(empty.fields.empty());
}

TEST(ParsersTest, NoFrontmatter)
{
    const Frontmatter none = readFrontmatter("# Title\n---\nname: x\n---\n");
    EXPECT_FALSE(none.present);
    EXPECT_TRUE(none.fields.empty());
    EXPECT_EQ(none.body, "# Title\n---\nname: x\n---\n");

    EXPECT_FALSE(readFrontmatter("---\nname: never closed\n").present);
    EXPECT_FALSE(readFrontmatter("").present);
}

// Cursor writes globs without quotes, which isn't valid YAML: read line by line instead.
TEST(ParsersTest, FrontmatterThatIsNotYamlIsReadLineByLine)
{
    const Frontmatter cursor = readFrontmatter(
        "---\n"
        "description: Styles\n"
        "globs: *.css, **/*.scss\n"
        "alwaysApply: false\n"
        "paths:\n"
        "  - \"*.ts\"\n"
        "  - src/**\n"
        "empty:\n"
        "---\n");
    EXPECT_TRUE(cursor.present);
    EXPECT_FALSE(cursor.strictYaml);
    EXPECT_EQ(cursor.fields, json::parse(R"({
        "description": "Styles", "globs": "*.css, **/*.scss", "alwaysApply": false,
        "paths": ["*.ts", "src/**"], "empty": null
    })"));
}

// ---- Config data ----

TEST(ParsersTest, DataFormatFromTheExtension)
{
    EXPECT_EQ(dataFormatOf(".claude/skills/pdf/SKILL.md"), DataFormat::Frontmatter);
    EXPECT_EQ(dataFormatOf(".cursor/rules/style.mdc"), DataFormat::Frontmatter);
    EXPECT_EQ(dataFormatOf(".mcp.json"), DataFormat::Json);
    EXPECT_EQ(dataFormatOf(".codex/config.toml"), DataFormat::Toml);
    EXPECT_EQ(dataFormatOf(".github/workflows/copilot-setup-steps.yml"), DataFormat::Yaml);
    EXPECT_EQ(dataFormatOf(".codex/rules/default.rules"), DataFormat::None);
    EXPECT_EQ(dataFormatOf(".cursorignore"), DataFormat::None);
}

TEST(ParsersTest, ReadConfigData)
{
    const ConfigData agent = readConfigData(".claude/agents/tester.md", "---\ntools: Read, Bash\n---\nRun tests.");
    EXPECT_EQ(agent.format, DataFormat::Frontmatter);
    EXPECT_TRUE(agent.ok);
    EXPECT_EQ(agent.data, json::parse(R"({"tools": "Read, Bash"})"));

    const ConfigData plain = readConfigData("CLAUDE.md", "# Project");
    EXPECT_TRUE(plain.ok);
    EXPECT_TRUE(plain.data.empty());

    const ConfigData settings = readConfigData(".claude/settings.json", R"json({"permissions": {"allow": ["Bash(npm test)"]}})json");
    EXPECT_EQ(settings.format, DataFormat::Json);
    EXPECT_EQ(settings.data["permissions"]["allow"][0], "Bash(npm test)");

    const ConfigData broken = readConfigData(".gemini/commands/x.toml", "prompt = ");
    EXPECT_FALSE(broken.ok);
    EXPECT_TRUE(broken.data.is_null());

    const ConfigData rules = readConfigData(".codex/rules/default.rules", "prefix_rule(...)");
    EXPECT_EQ(rules.format, DataFormat::None);
    EXPECT_TRUE(rules.data.is_null());
}

// ---- Starlark ----

TEST(ParsersTest, StarlarkCallsWithLiteralArgumentsAreRead)
{
    const std::string text = R"star(# Codex rules
prefix_rule(
    pattern = ["gh", "pr", ["view", "list"]],   # alternatives
    decision = "prompt",
    justification = 'Viewing PRs needs approval',
)

network_rule(host="api.github.com", protocol="https", decision="allow"); host_executable(name = "git", paths = ["/usr/bin/git"])
prefix_rule(pattern = ["rm", "-rf"], decision = "forbidden", canonical_matching = True, limit = -1, extra = None)
)star";
    const StarlarkFile file = readStarlarkCalls(text);
    ASSERT_EQ(file.calls.size(), 2u);

    EXPECT_EQ(file.calls[0].function, "prefix_rule");
    EXPECT_EQ(file.calls[0].line, 2);
    EXPECT_EQ(file.calls[0].keywords["pattern"], json::parse(R"(["gh", "pr", ["view", "list"]])"));
    EXPECT_EQ(file.calls[0].keywords["justification"], "Viewing PRs needs approval");

    EXPECT_EQ(file.calls[1].line, 9);
    EXPECT_EQ(file.calls[1].keywords["canonical_matching"], true);
    EXPECT_EQ(file.calls[1].keywords["limit"], -1);
    EXPECT_TRUE(file.calls[1].keywords["extra"].is_null());

    ASSERT_EQ(file.unread.size(), 1u);     // two calls on one line are not read
    EXPECT_EQ(file.unread[0].line, 8);
}

TEST(ParsersTest, StarlarkStatementsThatArentLiteralCallsAreReported)
{
    const std::string text = "load(\"//x.star\", \"helper\")\n"
                             "GIT = \"git\"\n"
                             "prefix_rule(pattern = [GIT, \"push\"])\n"
                             "for word in [\"a\", \"b\"]:\n"
                             "    prefix_rule(pattern = [\"a\"])\n"
                             "prefix_rule(pattern = [\"ls\"], decision = \"allow\" + \"\")\n"
                             "prefix_rule(pattern = [r\"\\d+\", \"x\\d\"])\n"
                             "prefix_rule(pattern = [\"unclosed\"\n"
                             "prefix_rule(pattern = [\"swallowed\"])\n";
    const StarlarkFile file = readStarlarkCalls(text);
    ASSERT_EQ(file.calls.size(), 2u);
    EXPECT_EQ(file.calls[0].function, "load");     // a literal call: what to do with it is the caller's choice
    EXPECT_EQ(file.calls[1].line, 7);
    EXPECT_EQ(file.calls[1].keywords["pattern"], json::parse(R"(["\\d+", "x\\d"])"));

    std::vector<int> lines;
    for (const StarlarkStatement& statement : file.unread)
        lines.push_back(statement.line);
    // Line 5 is inside the loop; line 8 leaves a bracket open, which takes in line 9.
    EXPECT_EQ(lines, (std::vector<int>{2, 3, 4, 5, 6, 8}));
    EXPECT_EQ(file.unread[0].text, "GIT = \"git\"");
}

TEST(ParsersTest, StarlarkDeepNestingIsNotRead)
{
    std::string text = "prefix_rule(pattern = " + std::string(100, '[') + std::string(100, ']') + ")\n";
    const StarlarkFile file = readStarlarkCalls(text);
    EXPECT_TRUE(file.calls.empty());
    EXPECT_EQ(file.unread.size(), 1u);
}
