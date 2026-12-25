#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <nlohmann/json.hpp>

// What context files (CLAUDE.md, AGENTS.md, copilot-instructions.md, ...) talk about: 16
// topics, found by matching the words of their Markdown headings against word lists.
enum class Topic
{
    // General
    SystemOverview,
    AIIntegration,
    Documentation,
    // Implementation
    Architecture,
    ImplementationDetails,
    // Build
    BuildAndRun,
    Testing,
    ConfigurationAndEnvironments,
    DevOps,
    // Management
    DevelopmentProcess,
    ProjectManagement,
    // Quality
    Maintenance,
    Debugging,
    Performance,
    Security,
    UIUX
};

// Every topic, in the enum's order.
const std::vector<Topic>& allTopics();

// "system_overview", "ai_integration", ... (the JSON names)
std::string_view toString(Topic topic);

// A Markdown heading ("## Testing" -> text "Testing", level 2).
struct Heading
{
    std::string text;   // as written, without the #s
    int level = 1;      // 1 to 6
    int line = 0;       // where, from 1
};

// The ATX headings ("# Title" to "###### Title") of a Markdown text, in order. Headings in
// fenced code blocks and the YAML frontmatter are skipped.
std::vector<Heading> findHeadings(const std::string& text);

// A heading reduced to lower-case words: "## 🧪 3. Build & Test (CI/CD)" -> "build and test ci cd".
std::string cleanHeading(const std::string& text);

// The topics a heading is about, from the words in it. Several are possible ("Build and
// Test Commands" is both BuildAndRun and Testing); none if no word matches.
std::set<Topic> classifyHeading(const std::string& text);

// A heading and its topics.
struct ClassifiedHeading
{
    Heading heading;
    std::set<Topic> topics;
    bool inherited = false;   // true if the topics are its parent section's (see findTopics)
};

// What one context file talks about.
struct FileTopics
{
    std::vector<ClassifiedHeading> headings;   // the H1 to H3 headings, title left out
    std::set<Topic> topics;                    // every topic of its headings
    std::string title;                         // the first H1 when it is the file's title, else ""
};

// Headings deeper than this level are left out.
constexpr int MAX_TOPIC_LEVEL = 3;

// Classifies the headings of a context file, down to MAX_TOPIC_LEVEL. A first heading that
// is an H1 without any topic ("# CLAUDE.md", "# My Project") is the title, not a section.
// A heading whose words match no topic is part of the section above it: "### Odds and Ends"
// under "## Coding Guidelines" takes that section's topics.
FileTopics findTopics(const std::string& text);

void to_json(nlohmann::json& j, const ClassifiedHeading& classified);
void to_json(nlohmann::json& j, const FileTopics& file);
