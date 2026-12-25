#include "topics.h"

#include <cctype>
#include <regex>
#include <sstream>

const std::vector<Topic>& allTopics()
{
    static const std::vector<Topic> topics = {
        Topic::SystemOverview, Topic::AIIntegration, Topic::Documentation,
        Topic::Architecture, Topic::ImplementationDetails,
        Topic::BuildAndRun, Topic::Testing, Topic::ConfigurationAndEnvironments, Topic::DevOps,
        Topic::DevelopmentProcess, Topic::ProjectManagement,
        Topic::Maintenance, Topic::Debugging, Topic::Performance, Topic::Security, Topic::UIUX
    };
    return topics;
}

std::string_view toString(Topic topic)
{
    switch (topic)
    {
        case Topic::SystemOverview:               return "system_overview";
        case Topic::AIIntegration:                return "ai_integration";
        case Topic::Documentation:                return "documentation";
        case Topic::Architecture:                 return "architecture";
        case Topic::ImplementationDetails:        return "implementation_details";
        case Topic::BuildAndRun:                  return "build_and_run";
        case Topic::Testing:                      return "testing";
        case Topic::ConfigurationAndEnvironments: return "configuration_and_environments";
        case Topic::DevOps:                       return "devops";
        case Topic::DevelopmentProcess:           return "development_process";
        case Topic::ProjectManagement:            return "project_management";
        case Topic::Maintenance:                  return "maintenance";
        case Topic::Debugging:                    return "debugging";
        case Topic::Performance:                  return "performance";
        case Topic::Security:                     return "security";
        case Topic::UIUX:                         return "ui_ux";
    }
    return "unknown";
}

// ---- Headings ---------------------------------------------------------------------------

static std::string trim(const std::string& text)
{
    const size_t first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return "";
    const size_t last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

// The number of spaces a line starts with.
static size_t indentOf(const std::string& line)
{
    size_t spaces = 0;
    while (spaces < line.size() && line[spaces] == ' ')
        ++spaces;
    return spaces;
}

// "```" or "~~~" (three or more) opening or closing a fenced code block, "" if the line isn't one.
static std::string fenceOf(const std::string& line)
{
    const size_t start = indentOf(line);
    if (start > 3 || start >= line.size() || (line[start] != '`' && line[start] != '~'))
        return "";
    size_t end = start;
    while (end < line.size() && line[end] == line[start])
        ++end;
    return end - start >= 3 ? line.substr(start, end - start) : "";
}

std::vector<Heading> findHeadings(const std::string& text)
{
    std::vector<Heading> headings;
    std::istringstream lines(text);
    std::string line;
    int number = 0;
    bool inFrontmatter = false;
    std::string openFence;   // the fence of the code block we are in, "" outside

    while (std::getline(lines, line))
    {
        ++number;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        // YAML frontmatter: from a "---" first line to the next "---".
        if (number == 1 && line == "---")
        {
            inFrontmatter = true;
            continue;
        }
        if (inFrontmatter)
        {
            if (line == "---" || line == "...")
                inFrontmatter = false;
            continue;
        }

        // A code block ends with a fence of the same character, at least as long.
        const std::string fence = fenceOf(line);
        if (!openFence.empty())
        {
            if (!fence.empty() && fence[0] == openFence[0] && fence.size() >= openFence.size())
                openFence.clear();
            continue;
        }
        if (!fence.empty())
        {
            openFence = fence;
            continue;
        }

        // "## Title": up to 3 spaces, 1 to 6 #s, then a space (or nothing).
        const size_t start = indentOf(line);
        if (start > 3 || start >= line.size() || line[start] != '#')
            continue;
        size_t end = start;
        while (end < line.size() && line[end] == '#')
            ++end;
        const int level = static_cast<int>(end - start);
        if (level > 6 || (end < line.size() && line[end] != ' ' && line[end] != '\t'))
            continue;   // "#hashtag" or "#######"

        // A closing run of #s ("## Title ##") is not part of the title.
        std::string title = trim(line.substr(end));
        const size_t closing = title.find_last_not_of('#');
        if (closing == std::string::npos)
            title.clear();
        else if (closing + 1 < title.size() && (title[closing] == ' ' || title[closing] == '\t'))
            title = trim(title.substr(0, closing));
        if (title.empty())
            continue;

        headings.push_back(Heading{title, level, number});
    }
    return headings;
}

std::string cleanHeading(const std::string& text)
{
    // Letters and digits are kept (in lower case), "&" becomes "and", anything else (other
    // punctuation, emoji, accented letters) separates words.
    std::string spaced;
    for (char c : text)
    {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 128 && std::isalnum(u))
            spaced += static_cast<char>(std::tolower(u));
        else if (c == '&')
            spaced += " and ";
        else
            spaced += ' ';
    }

    // One space between words, none around them.
    std::string cleaned;
    for (char c : spaced)
    {
        if (c == ' ' && (cleaned.empty() || cleaned.back() == ' '))
            continue;
        cleaned += c;
    }
    if (!cleaned.empty() && cleaned.back() == ' ')
        cleaned.pop_back();
    return cleaned;
}

// ---- Classifying ------------------------------------------------------------------------

// The words that point to a topic, matched as whole words in a cleaned heading.
// A generic rule ("Guidelines", "Overview", "Commands") only counts when no other rule matched.
struct TopicRule
{
    Topic topic;
    std::regex words;
    bool generic;
};

// A regex matching any of the words ("a|b c|d") as whole words.
static std::regex anyOf(const std::string& words)
{
    return std::regex("\\b(" + words + ")\\b");
}

static const std::vector<TopicRule>& topicRules()
{
    static const std::vector<TopicRule> rules = {
        // General
        {Topic::SystemOverview, anyOf(
            "overview|about|introduction|intro|purpose|what is|what this is|description|summary|"
            "background|goals?|features?|mission|vision|project info|project information"), true},
        {Topic::AIIntegration, anyOf(
            "ai|llms?|agents?|agentic|claude|copilot|cursor|codex|gemini|assistants?|mcp|"
            "model context protocol|prompts|prompting|system prompts?|prompt engineering|prompt files?|sub ?agents?|"
            "skills?|memory bank"), false},
        {Topic::Documentation, anyOf(
            "docs?|documentation|documenting|references?|resources|links|useful links|further reading|"
            "see also|readme|learn more|glossary|wiki"), false},

        // Implementation
        {Topic::Architecture, anyOf(
            "architecture|architectural|structure|layout|directory|directories|folders?|organi[sz]ation|"
            "components?|modules?|packages|monorepo|workspaces?|design(?! system| tokens)|data flow|"
            "data model|codebase|code base|tech stack|technology stack|stack|technologies|key files|"
            "important files|file map|entry points?|core concepts|concepts|domain|entities|services|layers?"), false},
        {Topic::Architecture, anyOf("files"), true},
        {Topic::ImplementationDetails, anyOf(
            "code style|coding style|style guide|naming|formatting|indentation|lint|linting|linter|typescript|"
            "javascript|python|rust|java|kotlin|swift|react|types?|typing|type safety|imports?|exports?|"
            "implementation|patterns?|idioms|api design|api conventions|functions|classes|comments|"
            "state management|async|database|data access"), false},
        {Topic::ImplementationDetails, anyOf(
            "guidelines|rules|conventions|standards|best practices|principles|dos and don ts|"
            "do s and don ts|tips|notes|important|critical|style"), true},

        // Build
        {Topic::BuildAndRun, anyOf(
            "build|builds|building|compile|compiling|compilation|getting started|get started|quick ?start|"
            "install|installation|installing|usage|run|running|how to run|dev server|development server|"
            "local development|makefile|npm|pnpm|yarn|cargo|gradle|maven|cmake|bazel"), false},
        {Topic::BuildAndRun, anyOf("commands|scripts|common commands"), true},
        {Topic::Testing, anyOf(
            "tests?|testing|tested|e2e|end to end|unit|integration tests?|coverage|specs?|test driven|tdd|"
            "qa|quality assurance|verification|verify|validation|validating|playwright|jest|vitest|pytest|cypress|"
            "fixtures"), false},
        {Topic::ConfigurationAndEnvironments, anyOf(
            "config|configs|configuration|configuring|settings|environments?|env|env vars|"
            "environment variables|package management|package manager|toolchain|node version|"
            "python version|supported versions|"
            "virtual env|venv|devcontainer|dev container"), false},
        {Topic::ConfigurationAndEnvironments, anyOf(
            "setup|set up|setting up|prerequisites|requirements|dependencies|dependency|deps|"
            "tooling|tools"), true},
        {Topic::DevOps, anyOf(
            "deploy|deploys|deployment|deployments|deploying|release|releases|releasing|ci|cd|"
            "continuous integration|continuous deployment|github actions|docker|dockerfile|"
            "containers?|kubernetes|k8s|helm|terraform|hosting|production|staging|"
            "monitoring|observability|publish|publishing|versioning|devops|cloud|aws|azure|"
            "gcp|vercel"), false},
        {Topic::DevOps, anyOf("pipelines?|infrastructure|infra|operations"), true},

        // Management
        {Topic::DevelopmentProcess, anyOf(
            "git|commits?|commit messages?|committing|pull requests?|prs?|branch|branches|branching|"
            "contributing|contribution|contributions|code review|review|reviews|reviewing|"
            "development process|changelog|changesets?|merge|merging|issues|issue tracking|"
            "conventional commits"), false},
        {Topic::DevelopmentProcess, anyOf("workflow|workflows|process"), true},
        {Topic::ProjectManagement, anyOf(
            "roadmap|todos?|to do|task list|task management|planning|plans?|status|project status|"
            "current status|milestones?|progress|backlog|priorities|current focus|next steps|phases?|"
            "sprint|timeline"), false},

        // Quality
        {Topic::Maintenance, anyOf(
            "maintenance|maintain|maintaining|maintainability|maintainable|refactor|refactoring|clean up|"
            "cleanup|clean code|technical debt|tech debt|readability|readable|deprecated|deprecation|"
            "deprecations|legacy|upgrades?|upgrading|migration guide|dead code|code health|code quality|"
            "backward compatibility|backwards compatibility|breaking changes?"), false},
        {Topic::Debugging, anyOf(
            "debug|debugging|troubleshoot|troubleshooting|errors?|error handling|exceptions?|"
            "common issues|known issues|common problems|common pitfalls|common mistakes|pitfalls|gotchas|"
            "caveats|faq|logging|logs|diagnostics|bugs?|bug fixing|when stuck|if stuck"), false},
        {Topic::Performance, anyOf(
            "performance|perf|optimi[sz]ation|optimi[sz]ations|optimi[sz]ing|optimi[sz]e|caching|cache|"
            "speed|fast|faster|efficiency|efficient|benchmarks?|benchmarking|profiling|latency|"
            "memory usage|scalability|bundle size"), false},
        {Topic::Security, anyOf(
            "security|secure|secrets?|credentials?|api keys?|auth|authentication|authorization|"
            "permissions?|vulnerability|vulnerabilities|privacy|sensitive|sensitive data|sandbox|"
            "sandboxing|access control|threat model|compliance|pii|encryption"), false},
        {Topic::UIUX, anyOf(
            "ui|ux|user interface|user experience|design system|design tokens|accessibility|a11y|styling|"
            "styles|css|scss|tailwind|themes?|theming|frontend|front end|i18n|internationali[sz]ation|"
            "locali[sz]ation|l10n|responsive|icons|animations?|colors?|typography|dark mode|figma"), false},
    };
    return rules;
}

std::set<Topic> classifyHeading(const std::string& text)
{
    const std::string words = cleanHeading(text);
    std::set<Topic> specific;
    std::set<Topic> generic;
    for (const TopicRule& rule : topicRules())
    {
        if (!std::regex_search(words, rule.words))
            continue;
        if (rule.generic)
            generic.insert(rule.topic);
        else
            specific.insert(rule.topic);
    }
    return specific.empty() ? generic : specific;
}

FileTopics findTopics(const std::string& text)
{
    FileTopics file;
    const std::vector<Heading> headings = findHeadings(text);

    int h1Count = 0;
    for (const Heading& heading : headings)
    {
        if (heading.level == 1)
            ++h1Count;
    }

    // The topics of the sections we are in, by level: sections[2] is the current H2's.
    // A heading closes the deeper sections.
    std::vector<std::set<Topic>> sections(MAX_TOPIC_LEVEL + 1);
    for (size_t i = 0; i < headings.size(); ++i)
    {
        const Heading& heading = headings[i];
        if (heading.level > MAX_TOPIC_LEVEL)
            continue;
        ClassifiedHeading classified{heading, classifyHeading(heading.text)};

        // The title: a first H1 that names the file or project ("# CLAUDE.md", "# Acme API").
        // Either it is the only H1 with sections under it, or it matches no topic.
        if (i == 0 && heading.level == 1 &&
            ((h1Count == 1 && headings.size() > 1) || classified.topics.empty()))
        {
            file.title = heading.text;
            continue;
        }

        // No topic of its own: the nearest enclosing section's, if it has some.
        if (classified.topics.empty())
        {
            for (int level = heading.level - 1; level >= 1; --level)
            {
                if (!sections[level].empty())
                {
                    classified.topics = sections[level];
                    classified.inherited = true;
                    break;
                }
            }
        }

        sections[heading.level] = classified.topics;
        for (int level = heading.level + 1; level <= MAX_TOPIC_LEVEL; ++level)
            sections[level].clear();

        file.topics.insert(classified.topics.begin(), classified.topics.end());
        file.headings.push_back(classified);
    }
    return file;
}

// ---- JSON -------------------------------------------------------------------------------

static nlohmann::json topicNames(const std::set<Topic>& topics)
{
    nlohmann::json names = nlohmann::json::array();
    for (Topic topic : allTopics())   // in allTopics() order
    {
        if (topics.count(topic) > 0)
            names.push_back(std::string(toString(topic)));
    }
    return names;
}

void to_json(nlohmann::json& j, const ClassifiedHeading& classified)
{
    j = nlohmann::json{
        {"text", classified.heading.text},
        {"level", classified.heading.level},
        {"line", classified.heading.line},
        {"topics", topicNames(classified.topics)},
        {"inherited", classified.inherited}
    };
}

void to_json(nlohmann::json& j, const FileTopics& file)
{
    j = nlohmann::json{
        {"title", file.title},
        {"topics", topicNames(file.topics)},
        {"headings", file.headings}
    };
}
