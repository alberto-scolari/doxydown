/**
 * Unit tests for the text sanitization utilities in Sanitize.hpp.
 *
 * - html_escaped / htmlize(): escapes characters that are special in HTML or
 *   Markdown, plus "operator[]" (whose brackets would otherwise be read as a
 *   Markdown link).
 * - sanitized / sanitize(): turns a name into a string usable as a path or an
 *   anchor: whitespace is dropped, [A-Za-z0-9_./\] are kept, any other byte
 *   becomes "_uXXXX" (its hex value), and the output is capped at 250 chars.
 * - liner / line(): joins lines, replacing every newline together with the
 *   whitespace around it by a single space.
 * - brief(): the first sentence of an entity's docs, or the whole docs if no
 *   sentence can be found.
 * - get_title(): the title of Titled entities, the name of the other ones.
 */
#include <doxydown/generation/Sanitize.hpp>

#include <doxydown/Doc.hpp>
#include <doxydown/entities/FileEntity.hpp>
#include <doxydown/entities/FwdList.hpp>
#include <doxydown/entities/FwdRef.hpp>
#include <doxydown/entities/GroupEntity.hpp>
#include <doxydown/entities/MacroEntity.hpp>
#include <doxydown/entities/RootEntity.hpp>
#include <doxydown/entities/TextCoordinates.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <format>
#include <string>
#include <string_view>

namespace {

// ---------------------------------------------------------------------------
// html_escaped / htmlize()
// ---------------------------------------------------------------------------

TEST(HtmlizeTest, PlainTextIsUnchanged) {
  EXPECT_EQ(htmlize(""), "");
  EXPECT_EQ(htmlize("plain text 123 _-+=/()[]{}"), "plain text 123 _-+=/()[]{}");
}

TEST(HtmlizeTest, EscapesEachSpecialCharacter) {
  EXPECT_EQ(htmlize("&"), "&amp;");
  EXPECT_EQ(htmlize("<"), "&lt;");
  EXPECT_EQ(htmlize(">"), "&gt;");
  EXPECT_EQ(htmlize("\""), "&quot;");
  EXPECT_EQ(htmlize("'"), "&apos;");
  EXPECT_EQ(htmlize("*"), "&#42;");
}

TEST(HtmlizeTest, EscapesInsideText) {
  EXPECT_EQ(htmlize("std::vector<int*> v;"), "std::vector&lt;int&#42;&gt; v;");
  EXPECT_EQ(htmlize("a && b"), "a &amp;&amp; b");
  EXPECT_EQ(htmlize("const char* s = \"x\";"), "const char&#42; s = &quot;x&quot;;");
}

TEST(HtmlizeTest, AmpersandIsNotDoubleEscapedAway) {
  // an existing entity is escaped again: the input is text, not HTML
  EXPECT_EQ(htmlize("&lt;"), "&amp;lt;");
}

TEST(HtmlizeTest, OperatorBracketsAreEscaped) {
  EXPECT_EQ(htmlize("operator[]"), "operator&#91;&#93;");
  EXPECT_EQ(htmlize("T& operator[](std::size_t i)"),
            "T&amp; operator&#91;&#93;(std::size_t i)");
  EXPECT_EQ(htmlize("operator[]operator[]"), "operator&#91;&#93;operator&#91;&#93;");
}

TEST(HtmlizeTest, OtherBracketsAreKept) {
  EXPECT_EQ(htmlize("a[0]"), "a[0]");
  EXPECT_EQ(htmlize("operator["), "operator[");
  EXPECT_EQ(htmlize("operator()"), "operator()");
}

TEST(HtmlizeTest, FormatterMatchesHtmlize) {
  constexpr std::string_view s = "x < y && *p";
  EXPECT_EQ(std::format("[{}]", html_escaped{s}), "[" + htmlize(s) + "]");
}

// ---------------------------------------------------------------------------
// sanitized / sanitize()
// ---------------------------------------------------------------------------

TEST(SanitizeTest, KeepsAllowedCharacters) {
  EXPECT_EQ(sanitize(""), "");
  EXPECT_EQ(sanitize("abcXYZ019"), "abcXYZ019");
  EXPECT_EQ(sanitize("my_name.hpp"), "my_name.hpp");
  EXPECT_EQ(sanitize("dir/sub\\file"), "dir/sub\\file");
}

TEST(SanitizeTest, DropsWhitespace) {
  EXPECT_EQ(sanitize(" a b\tc\nd\re\vf\fg "), "abcdefg");
  EXPECT_EQ(sanitize("operator new"), "operatornew");
  EXPECT_EQ(sanitize(" \t\n"), "");
}

TEST(SanitizeTest, EncodesOtherCharactersAsHex) {
  EXPECT_EQ(sanitize(":"), "_u003a");
  EXPECT_EQ(sanitize("-"), "_u002d");
  EXPECT_EQ(sanitize("ns::f"), "ns_u003a_u003af");
  EXPECT_EQ(sanitize("operator=="), "operator_u003d_u003d");
  EXPECT_EQ(sanitize("operator<<"), "operator_u003c_u003c");
  EXPECT_EQ(sanitize("~Foo"), "_u007eFoo");
  EXPECT_EQ(sanitize("operator[]"), "operator_u005b_u005d");
}

TEST(SanitizeTest, EncodesEachByteOfNonAscii) {
  // "é" is 0xC3 0xA9 in UTF-8: each byte is encoded as unsigned
  EXPECT_EQ(sanitize("caf\xC3\xA9"), "caf_u00c3_u00a9");
  EXPECT_EQ(sanitize(std::string_view{"\x00", 1}), "_u0000");
  EXPECT_EQ(sanitize("\xFF"), "_u00ff");
}

TEST(SanitizeTest, DifferentOperatorsGetDifferentNames) {
  EXPECT_NE(sanitize("operator+"), sanitize("operator-"));
  EXPECT_NE(sanitize("operator<"), sanitize("operator<="));
}

TEST(SanitizeTest, SlashIsKept) {
  // documents current behavior: '/' survives sanitization, so names
  // containing it (e.g. "operator/") produce nested paths
  EXPECT_EQ(sanitize("operator/"), "operator/");
  EXPECT_EQ(sanitize("operator/="), "operator/_u003d");
}

constexpr std::size_t kMaxSize = 250;

TEST(SanitizeTest, ShortOutputIsNotTruncated) {
  const std::string s(kMaxSize, 'a');
  EXPECT_EQ(sanitize(s), s);
}

TEST(SanitizeTest, LongAlnumOutputIsTruncated) {
  const std::string s(kMaxSize + 50, 'a');
  EXPECT_EQ(sanitize(s), std::string(kMaxSize, 'a'));
}

TEST(SanitizeTest, WhitespaceDoesNotCountTowardsLimit) {
  std::string s;
  for (std::size_t i = 0; i < kMaxSize; ++i) {
    s += "a ";
  }
  EXPECT_EQ(sanitize(s), std::string(kMaxSize, 'a'));
}

TEST(SanitizeTest, LongEncodedOutputIsTruncatedInsideEscape) {
  // 248 'a' + ":" -> 248 chars + 2 of the 6 chars of "_u003a"
  const std::string s = std::string(kMaxSize - 2, 'a') + ":b";
  const std::string res = sanitize(s);
  EXPECT_EQ(res.size(), kMaxSize);
  EXPECT_EQ(res, std::string(kMaxSize - 2, 'a') + "_u");
}

TEST(SanitizeTest, OnlyEncodedCharactersAreTruncated) {
  const std::string s(100, ':'); // 100 * 6 = 600 chars before truncation
  const std::string res = sanitize(s);
  EXPECT_EQ(res.size(), kMaxSize);
  EXPECT_TRUE(res.starts_with("_u003a_u003a"));
}

TEST(SanitizeTest, FormatterMatchesSanitize) {
  constexpr std::string_view s = "ns::my type";
  EXPECT_EQ(std::format("{}/index.md", sanitized{s}), sanitize(s) + "/index.md");
}

// ---------------------------------------------------------------------------
// liner / line()
// ---------------------------------------------------------------------------

TEST(LineTest, TextWithoutNewlinesIsUnchanged) {
  EXPECT_EQ(line(""), "");
  EXPECT_EQ(line("single line"), "single line");
  // whitespace not adjacent to a newline is kept as is
  EXPECT_EQ(line("a \t b"), "a \t b");
}

TEST(LineTest, NewlineBecomesSpace) {
  EXPECT_EQ(line("a\nb"), "a b");
  EXPECT_EQ(line("a\nb\nc"), "a b c");
}

TEST(LineTest, SurroundingWhitespaceIsCollapsed) {
  EXPECT_EQ(line("a  \n\t b"), "a b");
  EXPECT_EQ(line("a\r\nb"), "a b");
  EXPECT_EQ(line("first line\n    indented continuation"), "first line indented continuation");
}

TEST(LineTest, ConsecutiveNewlinesBecomeOneSpace) {
  EXPECT_EQ(line("a\n\nb"), "a b");
  EXPECT_EQ(line("a\n \n \nb"), "a b");
}

TEST(LineTest, LeadingAndTrailingNewlinesBecomeSpaces) {
  EXPECT_EQ(line("\na\n"), " a ");
}

TEST(LineTest, FormatterMatchesLine) {
  constexpr std::string_view s = "a\n  b";
  EXPECT_EQ(std::format("<{}>", liner{s}), "<" + line(s) + ">");
}

// ---------------------------------------------------------------------------
// brief() and get_title()
// ---------------------------------------------------------------------------

class EntityTextTest: public ::testing::Test {
protected:
  FwdList<GroupEntity> groups{};
  FwdList<RootEntity> roots{};
  FwdList<FileEntity> files{};
  FwdList<MacroEntity> macros{};

  // a group whose docs are `docs`
  FwdRef<GroupEntity> group(std::string_view docs,
      std::string_view name = "grp", std::string_view title = "Group Title") {
    return *groups.emplace_back(name, title, docs);
  }

  std::string_view brief_of(std::string_view docs) {
    return brief(group(docs));
  }

  // a macro "#define <name> 1", which is not Titled
  FwdRef<MacroEntity> macro(std::string_view name, std::string_view docs = "") {
    FwdRef<FileEntity> file = *files.emplace_back("m.hpp", std::string{}, 1u);
    const std::string decl = std::format("#define {} 1", name);
    constexpr std::size_t offset = std::string_view{"#define "}.size();
    return *macros.emplace_back(std::string_view{decl},
      TextCoordinates{offset, name.size()}, file, 1u, 1u, Doc{docs}, true);
  }
};

TEST_F(EntityTextTest, GetTitleOfTitledEntities) {
  EXPECT_EQ(get_title(group("", "grp", "My Group")), "My Group");
  FwdRef<RootEntity> root = *roots.emplace_back("Project", "docs");
  EXPECT_EQ(get_title(root), "Project");
}

TEST_F(EntityTextTest, GetTitleOfOtherEntitiesIsName) {
  FwdRef<MacroEntity> m = macro("MY_MACRO");
  EXPECT_EQ(m->get_name(), "MY_MACRO");
  EXPECT_EQ(get_title(m), "MY_MACRO");
}

TEST_F(EntityTextTest, BriefIsFirstSentence) {
  EXPECT_EQ(brief_of("First sentence. Second one."), "First sentence.");
  EXPECT_EQ(brief_of("Is it? Yes."), "Is it?");
  EXPECT_EQ(brief_of("Wow! Done."), "Wow!");
  EXPECT_EQ(brief_of("Only one."), "Only one.");
}

TEST_F(EntityTextTest, BriefSentenceMayEndAtNewline) {
  EXPECT_EQ(brief_of("Ends here.\nNext line."), "Ends here.");
}

TEST_F(EntityTextTest, BriefSentenceMaySpanLines) {
  EXPECT_EQ(brief_of("A sentence\non two lines. Next."), "A sentence\non two lines.");
}

TEST_F(EntityTextTest, BriefKeepsLeadingWhitespace) {
  EXPECT_EQ(brief_of("  Leading. Next."), "  Leading.");
}

TEST_F(EntityTextTest, BriefWithoutTerminatorIsWholeDocs) {
  EXPECT_EQ(brief_of(""), "");
  EXPECT_EQ(brief_of("No terminator"), "No terminator");
  EXPECT_EQ(brief_of("Ends with a dot.but no space"), "Ends with a dot.but no space");
}

TEST_F(EntityTextTest, BriefIgnoresPunctuationInCode) {
  EXPECT_EQ(brief_of("Calls `a.b()` first. Next."), "Calls `a.b()` first.");
  EXPECT_EQ(brief_of("Returns `x?y:z`. Next."), "Returns `x?y:z`.");
}

TEST_F(EntityTextTest, BriefIgnoresPunctuationInLinks) {
  EXPECT_EQ(brief_of("See [a.b](http://x.y/z.html) here. Next."),
            "See [a.b](http://x.y/z.html) here.");
}

TEST_F(EntityTextTest, BriefIsAViewIntoDocs) {
  FwdRef<GroupEntity> g = group("First. Second.");
  std::string_view b = brief(g);
  EXPECT_EQ(b.data(), g->get_docs().data());
}

TEST_F(EntityTextTest, BriefWithColonOrSemicolonBeforeEnd) {
  EXPECT_EQ(brief_of("Returns: the value. Next."), "Returns: the value.");
  EXPECT_EQ(brief_of("First part; second part. Next."), "First part; second part.");
}

TEST_F(EntityTextTest, BriefWithInnerPunctuation) {
  EXPECT_EQ(brief_of("Version 1.2 is out. Next."), "Version 1.2 is out.");
  EXPECT_EQ(brief_of("Really?!No space. Next."), "Really?!No space.");
  EXPECT_EQ(brief_of("Opens file.txt now. Next."), "Opens file.txt now.");
}

TEST_F(EntityTextTest, BriefIgnoresSentenceEndInsideCode) {
  // ". " inside a code span does not end the sentence
  EXPECT_EQ(brief_of("Prints `a. b` twice. Next."), "Prints `a. b` twice.");
}

TEST_F(EntityTextTest, BriefIgnoresSentenceEndInsideLinkText) {
  EXPECT_EQ(brief_of("See [the docs. here](x.md) now. Next."),
            "See [the docs. here](x.md) now.");
}

TEST_F(EntityTextTest, BriefWithUnclosedCodeSpan) {
  // an unmatched backtick is an ordinary character
  EXPECT_EQ(brief_of("Unclosed `code. Next."), "Unclosed `code.");
}

TEST_F(EntityTextTest, BriefEndingAtEndOfDocs) {
  EXPECT_EQ(brief_of("Version 1.2 is out."), "Version 1.2 is out.");
  EXPECT_EQ(brief_of("Ends with ellipsis..."), "Ends with ellipsis...");
}

} // namespace
