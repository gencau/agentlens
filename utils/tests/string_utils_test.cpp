#include "../string_utils.h"

#include <gtest/gtest.h>

TEST(StringUtilsTest, StartsEndsAndContains)
{
    EXPECT_TRUE(startsWith("src/main.ts", "src/"));
    EXPECT_FALSE(startsWith("src", "src/"));
    EXPECT_TRUE(startsWith("anything", ""));
    EXPECT_TRUE(endsWith("renovate[bot]", "[bot]"));
    EXPECT_FALSE(endsWith("bot", "[bot]"));
    EXPECT_TRUE(contains("your-api-key", "your-"));
    EXPECT_FALSE(contains("api-key", "your-"));
}

TEST(StringUtilsTest, Lowercase)
{
    EXPECT_EQ(lowercase("README.MD"), "readme.md");
    EXPECT_EQ(lowercase("Caf\xC3\xA9"), "caf\xC3\xA9");   // UTF-8 bytes are kept
}

TEST(StringUtilsTest, TrimAndStrip)
{
    EXPECT_EQ(trim("  globs: *.ts \r"), "globs: *.ts");
    EXPECT_EQ(trim(" \t "), "");
    EXPECT_EQ(trim("\nkept\n"), "\nkept\n");   // only spaces, tabs and "\r"
    EXPECT_EQ(strip("'src/**'", "'", "'"), "src/**");
    EXPECT_EQ(strip("(see main.ts).", "(", ")."), "see main.ts");
    EXPECT_EQ(strip("''", "'", "'"), "");
}

TEST(StringUtilsTest, SplitLines)
{
    EXPECT_EQ(splitLines("a\r\nb\n"), (std::vector<std::string>{"a", "b", ""}));
    EXPECT_EQ(splitLines(""), (std::vector<std::string>{""}));
    EXPECT_EQ(splitLines("one"), (std::vector<std::string>{"one"}));
}
