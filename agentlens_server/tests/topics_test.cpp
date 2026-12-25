#include "../analytics/topics.h"

#include <gtest/gtest.h>

namespace
{
// The topic names of a heading, for short expectations.
std::set<Topic> topicsOf(const char* heading)
{
    return classifyHeading(heading);
}
}

TEST(TopicsTest, FindsAtxHeadingsWithTheirLevelAndLine)
{
    const std::string text = "# Title\n"
                             "Intro text\n"
                             "## Build ##\n"
                             "   ### Indented\n"
                             "#hashtag is not a heading\n"
                             "    # four spaces is code\n"
                             "####### seven is not a heading\n"
                             "##\n";
    const std::vector<Heading> headings = findHeadings(text);
    ASSERT_EQ(headings.size(), 3);
    EXPECT_EQ(headings[0].text, "Title");
    EXPECT_EQ(headings[0].level, 1);
    EXPECT_EQ(headings[0].line, 1);
    EXPECT_EQ(headings[1].text, "Build");   // closing #s dropped
    EXPECT_EQ(headings[1].level, 2);
    EXPECT_EQ(headings[2].text, "Indented");
    EXPECT_EQ(headings[2].line, 4);
}

TEST(TopicsTest, SkipsCodeBlocksAndFrontmatter)
{
    const std::string text = "---\n"
                             "description: a rule\n"
                             "# not a heading\n"
                             "---\n"
                             "## Testing\n"
                             "```bash\n"
                             "# a shell comment\n"
                             "```\n"
                             "~~~~\n"
                             "```\n"
                             "# still code\n"
                             "~~~~\n"
                             "## Security\n";
    const std::vector<Heading> headings = findHeadings(text);
    ASSERT_EQ(headings.size(), 2);
    EXPECT_EQ(headings[0].text, "Testing");
    EXPECT_EQ(headings[1].text, "Security");
}

TEST(TopicsTest, CleanHeadingKeepsLowerCaseWords)
{
    EXPECT_EQ(cleanHeading("🧪 3. Build & Test (CI/CD)"), "3 build and test ci cd");
    EXPECT_EQ(cleanHeading("**Code-Style**"), "code style");
    EXPECT_EQ(cleanHeading("Do's and Don'ts"), "do s and don ts");
}

TEST(TopicsTest, ClassifiesCommonHeadings)
{
    EXPECT_EQ(topicsOf("Project Overview"), std::set<Topic>{Topic::SystemOverview});
    EXPECT_EQ(topicsOf("Project Structure"), std::set<Topic>{Topic::Architecture});
    EXPECT_EQ(topicsOf("Code Style"), std::set<Topic>{Topic::ImplementationDetails});
    EXPECT_EQ(topicsOf("Development Commands"), std::set<Topic>{Topic::BuildAndRun});
    EXPECT_EQ(topicsOf("Running Tests"), (std::set<Topic>{Topic::BuildAndRun, Topic::Testing}));
    EXPECT_EQ(topicsOf("Environment Variables"), std::set<Topic>{Topic::ConfigurationAndEnvironments});
    EXPECT_EQ(topicsOf("CI/CD"), std::set<Topic>{Topic::DevOps});
    EXPECT_EQ(topicsOf("Commit Messages"), std::set<Topic>{Topic::DevelopmentProcess});
    EXPECT_EQ(topicsOf("Roadmap"), std::set<Topic>{Topic::ProjectManagement});
    EXPECT_EQ(topicsOf("Refactoring"), std::set<Topic>{Topic::Maintenance});
    EXPECT_EQ(topicsOf("Code Quality"), std::set<Topic>{Topic::Maintenance});
    EXPECT_EQ(topicsOf("Breaking Changes"), std::set<Topic>{Topic::Maintenance});
    EXPECT_EQ(topicsOf("Troubleshooting"), std::set<Topic>{Topic::Debugging});
    EXPECT_EQ(topicsOf("Performance"), std::set<Topic>{Topic::Performance});
    EXPECT_EQ(topicsOf("Security Considerations"), std::set<Topic>{Topic::Security});
    EXPECT_EQ(topicsOf("Accessibility"), std::set<Topic>{Topic::UIUX});
    EXPECT_EQ(topicsOf("Working with Claude"), std::set<Topic>{Topic::AIIntegration});
    EXPECT_EQ(topicsOf("Useful Links"), std::set<Topic>{Topic::Documentation});
}

// "Guidelines", "Overview", "Commands", "Workflow" and "Setup" only count alone.
TEST(TopicsTest, GenericWordsGiveWayToSpecificOnes)
{
    EXPECT_EQ(topicsOf("Guidelines"), std::set<Topic>{Topic::ImplementationDetails});
    EXPECT_EQ(topicsOf("Testing Guidelines"), std::set<Topic>{Topic::Testing});
    EXPECT_EQ(topicsOf("Architecture Overview"), std::set<Topic>{Topic::Architecture});
    EXPECT_EQ(topicsOf("Test Commands"), std::set<Topic>{Topic::Testing});
    EXPECT_EQ(topicsOf("Development Workflow"), std::set<Topic>{Topic::DevelopmentProcess});
    EXPECT_EQ(topicsOf("Git Workflow"), std::set<Topic>{Topic::DevelopmentProcess});
    EXPECT_EQ(topicsOf("Prerequisites"), std::set<Topic>{Topic::ConfigurationAndEnvironments});
    EXPECT_EQ(topicsOf("Testing Requirements"), std::set<Topic>{Topic::Testing});
    EXPECT_EQ(topicsOf("Environment Setup"), std::set<Topic>{Topic::ConfigurationAndEnvironments});
}

TEST(TopicsTest, WordsMatchWhole)
{
    EXPECT_TRUE(topicsOf("Maintainers").empty());                 // not "maintain"
    EXPECT_TRUE(topicsOf("Email").empty());                       // not "ai"
    EXPECT_EQ(topicsOf("Design System"), std::set<Topic>{Topic::UIUX});   // not architecture's "design"
    EXPECT_TRUE(topicsOf("Acme Widgets").empty());
}

// Words that often mean something else in a heading, seen in real files.
TEST(TopicsTest, AmbiguousWordsAreLeftOutOrGeneric)
{
    EXPECT_TRUE(topicsOf("Interactive: prompt user to sign in").empty());   // not AI prompts
    EXPECT_EQ(topicsOf("System Prompts"), std::set<Topic>{Topic::AIIntegration});
    EXPECT_EQ(topicsOf("turbo_tasks caching and invalidation"), std::set<Topic>{Topic::Performance});
    EXPECT_TRUE(topicsOf("Common Tasks").empty());                  // how-tos, not planning
    EXPECT_EQ(topicsOf("Task List"), std::set<Topic>{Topic::ProjectManagement});
    EXPECT_EQ(topicsOf("Compiler Pipeline Architecture"),           // the code, not CI
              std::set<Topic>{Topic::Architecture});
    EXPECT_EQ(topicsOf("CI Pipeline"), std::set<Topic>{Topic::DevOps});
    EXPECT_EQ(topicsOf("Infrastructure"), std::set<Topic>{Topic::DevOps});
    EXPECT_EQ(topicsOf("Commit and PR Style"), std::set<Topic>{Topic::DevelopmentProcess});
    EXPECT_EQ(topicsOf("Style"), std::set<Topic>{Topic::ImplementationDetails});
    EXPECT_TRUE(topicsOf("Zoom and context menu").empty());
    EXPECT_TRUE(topicsOf("When to bump the protocol version").empty());
}

TEST(TopicsTest, FirstH1IsTheTitle)
{
    const FileTopics file = findTopics("# CLAUDE.md\n## Overview\n## Testing\n#### Details\n");
    EXPECT_EQ(file.title, "CLAUDE.md");   // not AI integration
    ASSERT_EQ(file.headings.size(), 2);   // H4 left out
    EXPECT_EQ(file.topics, (std::set<Topic>{Topic::SystemOverview, Topic::Testing}));
}

TEST(TopicsTest, SeveralH1sAreSections)
{
    const FileTopics file = findTopics("# Setup\ntext\n# Testing\n");
    EXPECT_EQ(file.title, "");
    EXPECT_EQ(file.headings.size(), 2);

    // A first H1 without topic is still the title.
    const FileTopics named = findTopics("# Acme API\n# Testing\n");
    EXPECT_EQ(named.title, "Acme API");
    EXPECT_EQ(named.headings.size(), 1);

    // A lone H1 with nothing under it is the file's only section.
    const FileTopics lone = findTopics("# Testing\nRun npm test.\n");
    EXPECT_EQ(lone.title, "");
    EXPECT_EQ(lone.topics, std::set<Topic>{Topic::Testing});
}

// "### Odds and Ends" under "## Coding Guidelines" is about how to write code too. A heading
// closes the deeper sections: "### Misc" after "## Other" doesn't take the guidelines'.
TEST(TopicsTest, SubsectionsWithoutTopicTakeTheirSection)
{
    const FileTopics file = findTopics("# CLAUDE.md\n## Coding Guidelines\n### Odds and Ends\n"
                                       "## Acme\n### Misc\n");
    ASSERT_EQ(file.headings.size(), 4);
    EXPECT_EQ(file.headings[1].topics, std::set<Topic>{Topic::ImplementationDetails});
    EXPECT_TRUE(file.headings[1].inherited);
    EXPECT_FALSE(file.headings[0].inherited);
    EXPECT_TRUE(file.headings[3].topics.empty());
    EXPECT_FALSE(file.headings[3].inherited);
}

TEST(TopicsTest, ToJson)
{
    const FileTopics file = findTopics("# CLAUDE.md\n## Security\n## Misc\n");
    const auto expected = nlohmann::json::parse(R"({
        "title": "CLAUDE.md",
        "topics": ["security"],
        "headings": [
            {"text": "Security", "level": 2, "line": 2, "topics": ["security"], "inherited": false},
            {"text": "Misc", "level": 2, "line": 3, "topics": [], "inherited": false}
        ]
    })");
    EXPECT_EQ(nlohmann::json(file), expected);
}
