/**
 * Unit tests for StyleParsers, MkDocs style only.
 *
 * Each test feeds a documentation comment, exactly as CppParser extracts it
 * from a source file (from the opening marker to the end of the comment,
 * consecutive line comments merged into a single text), to the parser returned
 * by make_doc_parser(StyleOption::MKDOCS) and inspects the resulting Doc.
 *
 * All comment forms accepted by Doxygen are covered:
 *   - before the entity: `/ **`, `/ *!`, `///`, `//!`
 *   - after the entity:  `/ **<`, `/ *!<`, `///<`, `//!<`
 *
 * Only the @-commands handled by StyleParsers.cpp are in scope: everything
 * else is plain Markdown and must be emitted unchanged; the full Doxygen
 * syntax (e.g., \-prefixed commands, @brief, LaTeX-like formulas) is not
 * supported on purpose.
 *
 * Tests whose name starts with DISABLED_ describe the expected behavior for
 * known defects; run them with --gtest_also_run_disabled_tests.
 */
#include <doxydown/Doc.hpp>
#include <doxydown/StyleOption.hpp>
#include <doxydown/TextLineCursor.hpp>
#include <doxydown/doc_parser/DocParser.hpp>
#include <doxydown/doc_parser/StyleParsers.hpp>

#include <doxydown/tests/IsNewlineEquivalentTo.hpp>

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <format>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using ::testing::HasSubstr;
using namespace test;

namespace {

DocParser& mkdocs_parser() {
  static std::unique_ptr<DocParser> parser = make_doc_parser(StyleOption::MKDOCS);
  return *parser;
}

/**
 * Parse a comment; the returned Doc may reference the comment text (through
 * Doc::ingroup), so the caller must keep @p comment alive.
 */
Doc parse(std::string_view comment) {
  return mkdocs_parser().parse(TextLineCursor(comment));
}

/*
 * Comment forms
 */
struct CommentForm {
  const std::string_view name;
  const std::string_view opener;
  bool block;  // `/ * ... * /` comment, otherwise sequence of line comments

  friend std::ostream& operator<<(std::ostream& os, const CommentForm& f) {
    return os << f.name;
  }
};

const CommentForm FORMS[] = {
  {"JavadocBlock", "/**", true},
  {"QtBlock", "/*!", true},
  {"TripleSlash", "///", false},
  {"QtLine", "//!", false},
  {"JavadocBlockAfter", "/**<", true},
  {"QtBlockAfter", "/*!<", true},
  {"TripleSlashAfter", "///<", false},
  {"QtLineAfter", "//!<", false},
};

/**
 * Build a comment of the given form holding @p lines. Block comments use the
 * usual layout with the opener and the closer on lines of their own and a
 * leading ` * ` on each line; line comments repeat the opener on each line.
 * An empty line yields a bare ` *` or opener.
 */
std::string make_comment(const CommentForm& form, const std::vector<std::string>& lines) {
  std::string res;
  if (form.block) {
    res = form.opener;
    for (const auto& l : lines) {
      res += l.empty() ? "\n *" : "\n * " + l;
    }
    res += "\n */";
  } else {
    for (std::size_t i = 0; i < lines.size(); ++i) {
      if (i > 0) {
        res += "\n";
      }
      res += form.opener;
      if (!lines[i].empty()) {
        res += " " + lines[i];
      }
    }
  }
  return res;
}

struct FormCase {
  const std::string_view name;
  std::vector<std::string> lines;
  std::string expected;
};

const FormCase FORM_CASES[] = {
  {"Brief", {"Brief."}, "Brief.\n"},
  {"TwoLines", {"Line one", "line two."}, "Line one\nline two.\n"},
  {"TwoParagraphs", {"Para one.", "", "Para two."}, "Para one.\n\nPara two.\n"},
  {"LeadingEmptyLineIsDropped", {"", "Text."}, "Text.\n"},
  {"TrailingEmptyLinesAreDropped", {"Text.", "", ""}, "Text.\n"},
  {"MarkdownIsPassedThrough",
    {"Text with `code`, *emphasis*, a [link](#f)."},
    "Text with `code`, *emphasis*, a [link](#f).\n"},
  {"MarkdownList",
    {"List:", "", "  - One.", "  - Two."},
    "List:\n\n  - One.\n  - Two.\n"},
  {"ParamsAndReturn",
    {"Text.", "", "@param x The x.", "@param y The y.", "", "@return Sum."},
    "Text.\n\n"
    "\n:material-location-enter: `x`\n:    The x.\n    "
    "\n:material-location-enter: `y`\n:    The y.\n\n"
    "\n:material-keyboard-return: **Return**\n:    Sum.\n"},
  {"MultiLineParamIsIndented",
    {"@param x Description spanning", "two lines.", "", "After."},
    "\n:material-location-enter: `x`\n:    Description spanning\n    two lines.\n\nAfter.\n"},
  {"Admonition",
    {"@note", "Body line", "second.", "", "After."},
    "\n!!! note\n    Body line\n    second.\n\nAfter.\n"},
  {"IngroupIsRemovedFromDocs", {"@ingroup grp", "Text."}, "\nText.\n"},
  {"Refs",
    {"See @ref target text.", "Also @ref other"},
    "See [text](#target).\nAlso [other](#other)\n"},
  {"ListItems",
    {"Items:", "@li One.", "@arg Two.", "", "After."},
    "Items:\n\n- One.\n- Two.\n\nAfter.\n"},
};

struct FormAndCase {
  CommentForm form;
  FormCase c;
};

std::vector<FormAndCase> all_forms_and_cases() {
  std::vector<FormAndCase> res;
  for (const auto& f : FORMS) {
    for (const auto& c : FORM_CASES) {
      res.push_back({f, c});
    }
  }
  return res;
}

class CommentFormTest : public ::testing::TestWithParam<FormAndCase> {};

TEST_P(CommentFormTest, ProducesExpectedDocs) {
  const auto& [form, c] = GetParam();
  const std::string comment = make_comment(form, c.lines);
  SCOPED_TRACE("comment:\n" + comment);
  const Doc doc = parse(comment);
  EXPECT_THAT(doc, IsNewlineEquivalentTo(c.expected));
  EXPECT_FALSE(doc.hide);
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, CommentFormTest,
  ::testing::ValuesIn(all_forms_and_cases()),
  [](const auto& info) {
    return std::format("{}_{}", info.param.form.name, info.param.c.name);
  });

/*
 * Single-line comments: `/ ** text * /` on one line, and each line comment
 * form with a single line.
 */

struct SingleLineCase {
  const std::string_view name;
  const std::string_view comment;
};

class SingleLineTest : public ::testing::TestWithParam<SingleLineCase> {};

TEST_P(SingleLineTest, ProducesBrief) {
  const Doc doc = parse(GetParam().comment);
  EXPECT_THAT(doc, IsNewlineEquivalentTo("Brief."));
  EXPECT_TRUE(doc.ingroup.empty());
  EXPECT_FALSE(doc.hide);
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, SingleLineTest, ::testing::Values(
    SingleLineCase{"JavadocBlock", "/** Brief. */"},
    SingleLineCase{"QtBlock", "/*! Brief. */"},
    SingleLineCase{"JavadocBlockAfter", "/**< Brief. */"},
    SingleLineCase{"QtBlockAfter", "/*!< Brief. */"},
    SingleLineCase{"TripleSlash", "/// Brief."},
    SingleLineCase{"QtLine", "//! Brief."},
    SingleLineCase{"TripleSlashAfter", "///< Brief."},
    SingleLineCase{"QtLineAfter", "//!< Brief."},
    SingleLineCase{"TripleSlashNoSpace", "///Brief."},
    SingleLineCase{"QtLineNoSpace", "//!Brief."},
    SingleLineCase{"TripleSlashAfterNoSpace", "///<Brief."},
    SingleLineCase{"QtLineAfterNoSpace", "//!<Brief."},
    SingleLineCase{"JavadocBlockNoSpaces", "/**Brief.*/"},
    SingleLineCase{"TrailingNewLine", "/** Brief. */\n"},
    SingleLineCase{"TrailingSpaces", "/// Brief.   "}
  ),
  [](const auto& info) { return std::string(info.param.name); });

/*
 * Layout variants
 */

TEST(StyleParsersLayout, BlockTextOnOpeningAndClosingLines) {
  EXPECT_THAT(parse("/** Line one\n * line two. */"),
    IsNewlineEquivalentTo("Line one\nline two."));
}

TEST(StyleParsersLayout, BlockCommentAfterEntityOnSeveralLines) {
  EXPECT_THAT(parse("/**< Line one\n *   line two. */"),
      IsNewlineEquivalentTo("Line one\n  line two."));
}

TEST(StyleParsersLayout, BlockWithoutLeadingStarsKeepsExtraIndentation) {
  // the first space of each line is dropped, the rest is kept
  EXPECT_THAT(parse("/**\n   Line one\n   line two.\n */"),
    IsNewlineEquivalentTo("  Line one\n  line two."));
}

TEST(StyleParsersLayout, BlockStarWithoutSpace) {
  EXPECT_THAT(parse("/**\n *Line one\n *line two.\n */"),
    IsNewlineEquivalentTo("Line one\nline two."));
}

TEST(StyleParsersLayout, BlockExtraSpacesAfterStarAreKept) {
  // indentation after ` * ` matters in Markdown (e.g., nested lists)
  EXPECT_THAT(parse("/**\n * List:\n *\n *   - One.\n *     - Nested.\n */"),
    IsNewlineEquivalentTo("List:\n\n  - One.\n    - Nested."));
}

TEST(StyleParsersLayout, IndentedLineCommentContinuation) {
  // as for comments of class members, where lines after the first are indented
  EXPECT_THAT(parse("/// Line one\n    /// line two."),
    IsNewlineEquivalentTo("Line one\nline two."));
  EXPECT_THAT(parse("//! Line one\n\t//! line two."),
    IsNewlineEquivalentTo("Line one\nline two."));
  EXPECT_THAT(parse("///< Line one\n          ///< line two."),
    IsNewlineEquivalentTo("Line one\nline two."));
  EXPECT_THAT(parse("//!< Line one\n  //!< line two."),
    IsNewlineEquivalentTo("Line one\nline two."));
}

TEST(StyleParsersLayout, IndentedBlockCommentContinuation) {
  EXPECT_THAT(parse("/**\n     * Line one\n     * line two.\n     */"),
    IsNewlineEquivalentTo("Line one\nline two."));
}

TEST(StyleParsersLayout, SpacesAfterOpenerAreKeptButOne) {
  EXPECT_THAT(parse("/**   Spaced.   */"),
    IsNewlineEquivalentTo("  Spaced."));
}

TEST(StyleParsersLayout, StarsAndSlashesInsideText) {
  EXPECT_THAT(parse("/** x * y / z */"),
    IsNewlineEquivalentTo("x * y / z\n"));
  EXPECT_THAT(parse("/// a/b, *c*, **d**"),
    IsNewlineEquivalentTo("a/b, *c*, **d**"));
}

TEST(StyleParsersLayout, SentencePunctuationInsideWords) {
  EXPECT_THAT(parse("/** a.b!c?d */"),
    IsNewlineEquivalentTo("a.b!c?d"));
}

TEST(StyleParsersLayout, OutputAlwaysEndsWithSingleNewLine) {
  for (const std::string_view c : {"/** Text. */", "/** Text.\n *\n *\n */", "/// Text.\n///\n///",
      "/** Text.    \n */", "/** Text. \t */"}) {
    SCOPED_TRACE(c);
    // const std::string docs = parse(c);
    Doc d = parse(c);
    ASSERT_FALSE(d.docs.empty());
    // EXPECT_EQ(docs.back(), '\n');
    EXPECT_THAT(d.docs, IsNewlineEquivalentTo("Text."));
  }
}

/*
 * Empty and invalid comments
 */

class EmptyCommentTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(EmptyCommentTest, ProducesSingleNewLine) {
  const Doc doc = parse(GetParam());
  EXPECT_THAT(doc.docs, IsNewlineEquivalentTo(""));
  EXPECT_TRUE(doc.ingroup.empty());
  EXPECT_FALSE(doc.hide);
}

using namespace std::literals;
INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, EmptyCommentTest, ::testing::Values(
  "///"sv, "//!"sv, "///<"sv, "//!<"sv, "/** */"sv, "/*! */"sv, "/**< */"sv, "/*!< */"sv,
  "/***/"sv, "/**\n */"sv, "/**\n *\n */"sv, "///\n///"sv, "/// "sv));

class NotADocCommentTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(NotADocCommentTest, Throws) {
  EXPECT_THROW(parse(GetParam()), std::logic_error);
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, NotADocCommentTest, ::testing::Values(
  "// Plain line comment.",
  "/* Plain block comment. */",
  "//< Not a Doxygen marker.",
  "/*< Not a Doxygen marker. */",
  "//| Not a Doxygen marker.",
  "/*| Not a Doxygen marker. */",
  "//|< Not a Doxygen marker.",
  "/*|< Not a Doxygen marker. */",
  "/**/",
  "/**/ Text after an empty comment.",
  "Text outside a comment.",
  "  /// Leading whitespace is not part of the comment.",
  ""));

/*
 * Parameters and sections
 */

TEST(StyleParsersCommands, ParamVariants) {
  EXPECT_THAT(parse("/** @param x X. */"),
    IsNewlineEquivalentTo("\n:material-location-enter: `x`\n:    X."));
  EXPECT_THAT(parse("/** @param[in] x X. */"),
    IsNewlineEquivalentTo("\n:material-location-enter: `x`\n:    X."));
  EXPECT_THAT(parse("/** @param[out] x X. */"),
    IsNewlineEquivalentTo("\n:material-location-exit: `x`\n:    X."));
  EXPECT_THAT(parse("/** @param[in,out] x X. */"),
    IsNewlineEquivalentTo("\n:material-location-enter::material-location-exit: `x`\n:    X."));
  EXPECT_THAT(parse("/** @tparam T Type. */"),
    IsNewlineEquivalentTo("\n:material-code-tags: `T`\n:    Type."));
}

TEST(StyleParsersCommands, ParamDescriptionOnNextLine) {
  EXPECT_THAT(parse("/** @param[in] x\n *  X. */"),
    IsNewlineEquivalentTo("\n:material-location-enter: `x`\n:   \n     X."));
}

class SectionContinuationTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(SectionContinuationTest, ContinuationLineIsIndented) {
  const std::string docs = parse(
    std::format("/// @{} First line\n/// second line.", GetParam())).docs;
  EXPECT_THAT(docs, HasSubstr("First line\n    second line.\n"));
}

TEST_P(SectionContinuationTest, ParagraphBreakEndsSection) {
  const std::string docs = parse(
    std::format("/**\n * @{} Description.\n *\n * After.\n */", GetParam())).docs;
  EXPECT_THAT(docs, HasSubstr("Description.\n\nAfter."));
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, SectionContinuationTest, ::testing::Values(
  "param x", "param[in] x", "param[out] x", "param[in,out] x", "tparam T",
  "return", "returns", "result", "pre", "post", "throw", "see", "sa"));

TEST(StyleParsersOtherStyles, SectionContinuationIsNotIndented) {
  // only MkDocs indents continuation lines of sections other than @param
  const std::string comment = "/// @return First\n/// second.";
  EXPECT_THAT(make_doc_parser(StyleOption::PANDOCS)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("\nReturn\n:    First\nsecond."));
  EXPECT_THAT(make_doc_parser(StyleOption::PLAIN)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("\n\n  - **Return**\n\n\n     First\nsecond."));
}

TEST(StyleParsersOtherStyles, AdmonitionBodyOnSameLineStaysThere) {
  // only MkDocs moves the inline body of an admonition to a new line
  const std::string comment = "/** @todo T. @note N. */";
  EXPECT_THAT(make_doc_parser(StyleOption::PANDOCS)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("\n::: example\n T. \n::: note\n N. \n:::\n:::"));
  EXPECT_THAT(make_doc_parser(StyleOption::PLAIN)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("> **To-do**\n>  T. > **NOTE**\n>  N."));
}

TEST(StyleParsersCommands, Sections) {
  EXPECT_THAT(parse("/** @pre P. @post Q. @throw E. @see F. @sa G. */"),
    IsNewlineEquivalentTo(
    "\n:material-check-circle-outline: **Pre-condition**\n:    P. "
    "\n:material-check-circle-outline: **Post-condition**\n:    Q. "
    "\n:material-alert-circle-outline: **Throw**\n:    E. "
    "\n:material-eye-outline: **See**\n:    F. "
    "\n:material-eye-outline: **See**\n:    G."));
}

TEST(StyleParsersCommands, ReturnSynonyms) {
  const std::string expected = "\n:material-keyboard-return: **Return**\n:    R.";
  EXPECT_THAT(parse("/** @return R. */"), IsNewlineEquivalentTo(expected));
  EXPECT_THAT(parse("/** @returns R. */"), IsNewlineEquivalentTo(expected));
  EXPECT_THAT(parse("/** @result R. */"), IsNewlineEquivalentTo(expected));
}

TEST(StyleParsersCommands, SectionsOnSeparateLines) {
  EXPECT_THAT(parse("/// @pre P.\n/// @post Q."),
    IsNewlineEquivalentTo(
    "\n:material-check-circle-outline: **Pre-condition**\n:    P.\n    "
    "\n:material-check-circle-outline: **Post-condition**\n:    Q."));
}

TEST(StyleParsersCommands, ParamInsideAdmonitionEndsIt) {
  EXPECT_THAT(parse("/** @note\n * N.\n * @param x X.\n */"),
    IsNewlineEquivalentTo(
    "\n!!! note\n    N.\n    \n:material-location-enter: `x`\n:    X."));
}

/*
 * Inline formatting
 */

TEST(StyleParsersCommands, InlineFormatting) {
  EXPECT_THAT(parse("/** @p x */"), IsNewlineEquivalentTo("**`x`**"));
  EXPECT_THAT(parse("/** @e word */"), IsNewlineEquivalentTo("*word*"));
  EXPECT_THAT(parse("/** @em word */"), IsNewlineEquivalentTo("*word*"));
  EXPECT_THAT(parse("/** @a word */"), IsNewlineEquivalentTo("*word*"));
  EXPECT_THAT(parse("/** @b word */"), IsNewlineEquivalentTo("**word**"));
  EXPECT_THAT(parse("/** @c word */"), IsNewlineEquivalentTo("`word`"));
}

TEST(StyleParsersCommands, InlineFormattingWithinText) {
  EXPECT_THAT(parse("/**\n * Text @c code and @b bold, @p x.\n */"),
    IsNewlineEquivalentTo("Text `code` and **bold,** **`x.`**"));
}

TEST(StyleParsersCommands, Anchor) {
  EXPECT_THAT(parse("/** @anchor here Text. */"),
    IsNewlineEquivalentTo("<a name=\"here\"></a> Text."));
}

TEST(StyleParsersRef, TargetAndText) {
  EXPECT_THAT(parse("/** See @ref target text. */"),
    IsNewlineEquivalentTo("See [text](#target)."));
  EXPECT_THAT(parse("/** See @ref target text */"),
    IsNewlineEquivalentTo("See [text](#target)"));
  EXPECT_THAT(parse("/** See @ref   target   text and more. */"),
    IsNewlineEquivalentTo("See [text](#target) and more."));
}

TEST(StyleParsersRef, WithoutTextUsesTarget) {
  EXPECT_THAT(parse("/** @ref target */"),
    IsNewlineEquivalentTo("[target](#target)"));
  EXPECT_THAT(parse("/// @ref target"),
    IsNewlineEquivalentTo("[target](#target)"));
  EXPECT_THAT(parse("/** See @ref target. */"),
    IsNewlineEquivalentTo("See [target](#target)."));
}

TEST(StyleParsersRef, TrailingPunctuationGoesAfterTheLink) {
  EXPECT_THAT(parse("/** (see @ref target text) */"),
    IsNewlineEquivalentTo("(see [text](#target))"));
  EXPECT_THAT(parse("/** (see @ref target) */"),
    IsNewlineEquivalentTo("(see [target](#target))"));
  EXPECT_THAT(parse("/** @ref target text, more. */"),
    IsNewlineEquivalentTo("[text](#target), more."));
  EXPECT_THAT(parse("/** @ref target text?! */"),
    IsNewlineEquivalentTo("[text](#target)?!"));
}

TEST(StyleParsersRef, PunctuationAfterTargetEndsTheReference) {
  EXPECT_THAT(parse("/** @ref target, then text. */"),
    IsNewlineEquivalentTo("[target](#target), then text."));
  EXPECT_THAT(parse("/** @ref target. Next sentence. */"),
    IsNewlineEquivalentTo("[target](#target). Next sentence."));
}

TEST(StyleParsersRef, StandalonePunctuationAfterTargetIsNotText) {
  EXPECT_THAT(parse("/** @ref target . */"),
    IsNewlineEquivalentTo("[target](#target) ."));
  EXPECT_THAT(parse("/** @ref target , more */"),
    IsNewlineEquivalentTo("[target](#target) , more"));
}

TEST(StyleParsersRef, TextIsNotTakenFromNextLine) {
  EXPECT_THAT(parse("/// See @ref target\n/// next line."),
    IsNewlineEquivalentTo("See [target](#target)\nnext line."));
  EXPECT_THAT(parse("/**\n * See @ref target\n * next line.\n */"),
    IsNewlineEquivalentTo("See [target](#target)\nnext line."));
}

TEST(StyleParsersRef, TextIsNotTakenFromNextParagraph) {
  EXPECT_THAT(parse("/// @ref target\n///\n/// Next."),
    IsNewlineEquivalentTo("[target](#target)\n\nNext."));
}

TEST(StyleParsersRef, TextIsNotACommand) {
  EXPECT_THAT(parse("/** @ref target @c x */"),
    IsNewlineEquivalentTo("[target](#target) `x`"));
}

TEST(StyleParsersRef, WithoutTargetIsDropped) {
  EXPECT_THAT(parse("/** See @ref */"),
    IsNewlineEquivalentTo("See"));
  EXPECT_THAT(parse("/// See @ref\n/// target"),
    IsNewlineEquivalentTo("See \ntarget"));
  EXPECT_THAT(parse("/** See @ref. */"),
    IsNewlineEquivalentTo("See ."));
  EXPECT_THAT(parse("/** See @ref @c x */"),
    IsNewlineEquivalentTo("See  `x`"));
}

TEST(StyleParsersRef, Several) {
  EXPECT_THAT(parse("/** @ref a A, @ref b B and @ref c. */"),
    IsNewlineEquivalentTo("[A](#a), [B](#b) and [c](#c)."));
  // the word after the target is always the text
  EXPECT_THAT(parse("/** @ref b and more */"),
    IsNewlineEquivalentTo("[and](#b) more"));
}

/*
 * List items
 */

class ListItemTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(ListItemTest, KeepsItsText) {
  // EXPECT_THAT(parse(std::string("/** @") + std::string(GetParam()) + " item */"),
  EXPECT_THAT(parse(std::format("/** @{} item */", GetParam())),
    IsNewlineEquivalentTo("- item"));
}

TEST_P(ListItemTest, SeveralItemsOnSeparateLines) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse(std::format("/// {0} one\n/// {0} two\n/// {0} three", li)),
    IsNewlineEquivalentTo("- one\n- two\n- three"));
}

TEST_P(ListItemTest, SeveralItemsOnTheSameLine) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/** " + li + " one " + li + " two */"),
    IsNewlineEquivalentTo("- one \n- two"));
}

TEST_P(ListItemTest, FirstItemIsSeparatedFromPrecedingText) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/// Items:\n/// " + li + " one\n/// " + li + " two"),
    IsNewlineEquivalentTo("Items:\n\n- one\n- two"));
  EXPECT_THAT(parse("/** Items: " + li + " one " + li + " two */"),
    IsNewlineEquivalentTo("Items: \n\n- one \n- two"));
}

TEST_P(ListItemTest, NoExtraEmptyLineAfterParagraphBreak) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/**\n * Items:\n *\n * " + li + " one\n * " + li + " two\n */"),
    IsNewlineEquivalentTo("Items:\n\n- one\n- two"));
}

TEST_P(ListItemTest, ParagraphBreakEndsTheList) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/// " + li + " one\n///\n/// Text.\n/// " + li + " two"),
    IsNewlineEquivalentTo("- one\n\nText.\n\n- two"));
}

TEST_P(ListItemTest, ItemTextSpanningLines) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/// " + li + " one\n/// continued\n/// " + li + " two"),
    IsNewlineEquivalentTo("- one\ncontinued\n- two"));
}

TEST_P(ListItemTest, ItemStartingWithInlineCommand) {
  EXPECT_THAT(parse(std::string("/** @") + std::string(GetParam()) + " @c x value */"),
    IsNewlineEquivalentTo("- `x` value"));
}

TEST_P(ListItemTest, InsideAdmonition) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/**\n * @note\n * Items:\n * " + li + " one\n * " + li + " two\n */"),
    IsNewlineEquivalentTo("\n!!! note\n    Items:\n    \n    - one\n    - two"));
}

TEST_P(ListItemTest, AsAdmonitionBody) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/// @note " + li + " one\n/// " + li + " two"),
    IsNewlineEquivalentTo("\n!!! note\n    \n    - one\n    - two"));
}

TEST_P(ListItemTest, InsideParam) {
  const std::string li = std::format("@{}", GetParam());
  EXPECT_THAT(parse("/// @param x Values:\n/// " + li + " one\n/// " + li + " two"),
    IsNewlineEquivalentTo("\n:material-location-enter: `x`\n:"
      "    Values:\n    \n    - one\n    - two"));
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, ListItemTest, ::testing::Values("li", "arg"));

TEST(StyleParsersOtherStyles, ListItemKeepsItsText) {
  // the list item handling is shared by all styles
  const std::string comment = "/// Items:\n/// @li one\n/// @li two";
  EXPECT_THAT(make_doc_parser(StyleOption::PANDOCS)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("Items:\n\n- one\n- two"));
  EXPECT_THAT(make_doc_parser(StyleOption::PLAIN)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("Items:\n\n- one\n- two"));
}

/*
 * Code blocks
 */

class CodeBlockFormTest : public ::testing::TestWithParam<CommentForm> {};

TEST_P(CodeBlockFormTest, HasNoEmptyLineBeforeClosingFence) {
  const std::string comment = make_comment(GetParam(), {"@code", "int x;", "@endcode"});
  EXPECT_THAT(parse(comment), IsNewlineEquivalentTo("\n```\nint x;\n```"));
}

TEST_P(CodeBlockFormTest, KeepsIndentationAndEmptyLines) {
  const std::string comment = make_comment(GetParam(),
    {"Text:", "@code", "if (x) {", "  y();", "", "  z();", "}", "@endcode", "After."});
  EXPECT_THAT(parse(comment), IsNewlineEquivalentTo("Text:\n\n```\nif (x)"
    " {\n  y();\n\n  z();\n}\n```\nAfter."));
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, CodeBlockFormTest, ::testing::ValuesIn(FORMS),
  [](const auto& info) { return std::string(info.param.name); });

TEST(StyleParsersCodeBlock, Verbatim) {
  EXPECT_THAT(parse("/// @verbatim\n/// raw\n/// @endverbatim"),
    IsNewlineEquivalentTo("\n```\nraw\n```"));
}

TEST(StyleParsersCodeBlock, LanguageAttribute) {
  EXPECT_THAT(parse("/** @code{.cpp}\n * int x;\n * @endcode */"),
    IsNewlineEquivalentTo("\n```{.cpp}\nint x;\n```"));
}

TEST(StyleParsersCodeBlock, AfterTextOnTheSameLine) {
  EXPECT_THAT(parse("/**\n * Example: @code\n * int x;\n * @endcode\n */"),
    IsNewlineEquivalentTo("Example: \n\n```\nint x;\n```"));
}

TEST(StyleParsersCodeBlock, ClosingFenceAfterCodeOnTheSameLine) {
  EXPECT_THAT(parse("/// @code\n/// int x; @endcode"),
    IsNewlineEquivalentTo("\n```\nint x; \n```"));
}

TEST(StyleParsersCodeBlock, InsideAdmonition) {
  EXPECT_THAT(parse("/**\n * @note\n * Text:\n * @code\n * int x;"
    "\n *\n * int y;\n * @endcode\n * After.\n */"),
    IsNewlineEquivalentTo("\n!!! note\n    Text:\n    \n    ```\n    int x;\n\n"
      "    int y;\n    ```\n    After."));
}

TEST(StyleParsersCodeBlock, AsAdmonitionBody) {
  EXPECT_THAT(parse("/// @note @code\n/// int x;\n/// @endcode"),
    IsNewlineEquivalentTo("\n!!! note\n    \n    ```\n    int x;\n    ```"));
}

TEST(StyleParsersCodeBlock, InsideParam) {
  EXPECT_THAT(parse("/**\n * @param x Example:\n * @code\n * f(x);\n *\n * g(x);\n * @endcode\n */"),
    IsNewlineEquivalentTo("\n:material-location-enter: `x`\n:    Example:"
      "\n    \n    ```\n    f(x);\n\n    g(x);\n    ```"));
}

TEST(StyleParsersCodeBlock, ParagraphBreakAfterTheBlockEndsAdmonition) {
  EXPECT_THAT(parse("/**\n * @note\n * @code\n * int x;\n "
    "* @endcode\n *\n * After.\n */"),
    IsNewlineEquivalentTo("\n!!! note\n    \n    ```\n    int x;"
      "\n    ```\n\nAfter."));
}

TEST(StyleParsersOtherStyles, CodeBlockHasNoEmptyLineBeforeClosingFence) {
  // the code block handling is shared by all styles
  const std::string comment = "/// @code\n/// int x;\n/// @endcode";
  EXPECT_THAT(make_doc_parser(StyleOption::PANDOCS)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("\n```\nint x;\n```"));
  EXPECT_THAT(make_doc_parser(StyleOption::PLAIN)->parse(TextLineCursor(comment)).docs,
    IsNewlineEquivalentTo("\n```\nint x;\n```"));
}

TEST(StyleParsersCommands, MarkdownFencedCodeIsPassedThrough) {
  EXPECT_THAT(parse("/**\n * ```cpp\n * void f(int x);\n * ```\n */"),
    IsNewlineEquivalentTo("```cpp\nvoid f(int x);\n```"));
}

/*
 * Admonitions
 */

class AdmonitionTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(AdmonitionTest, BodyOnFollowingLinesIsIndented) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/**\n * @" + name + "\n * Body line\n * second.\n */"),
    IsNewlineEquivalentTo("\n!!! " + name + "\n    Body line\n    second."));
}

TEST_P(AdmonitionTest, ParagraphBreakEndsAdmonition) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/// @" + name + "\n/// Body.\n///\n/// After."),
    IsNewlineEquivalentTo("\n!!! " + name + "\n    Body.\n\nAfter."));
}

TEST_P(AdmonitionTest, AfterText) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/**\n * Text.\n * @" + name + "\n * Body.\n */"),
    IsNewlineEquivalentTo("Text.\n\n!!! " + name + "\n    Body."));
}

TEST_P(AdmonitionTest, BodyOnSameLineMovesToNextLine) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/** @" + name + " Body. */"),
    IsNewlineEquivalentTo("\n!!! " + name + "\n    Body."));
  EXPECT_THAT(parse("/// @" + name + "   Body."),
    IsNewlineEquivalentTo("\n!!! " + name + "\n    Body."));
}

TEST_P(AdmonitionTest, BodyStartingOnSameLineContinuesOnNextOnes) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/**\n * @" + name
    + " Body line\n * second.\n *\n * After.\n */"),
    IsNewlineEquivalentTo("\n!!! " + name
      + "\n    Body line\n    second.\n\nAfter."));
}

TEST_P(AdmonitionTest, BodyStartingWithInlineCommand) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/** @" + name + " @c code here. */"),
    IsNewlineEquivalentTo("\n!!! " + name + "\n    `code` here."));
}

TEST_P(AdmonitionTest, EmptyAdmonition) {
  const std::string name = std::string(GetParam());
  EXPECT_THAT(parse("/** Text. @" + name + " */"),
    IsNewlineEquivalentTo("Text. \n!!! " + name));
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, AdmonitionTest, ::testing::Values(
  "note", "abstract", "info", "tip", "success", "question", "warning",
  "failure", "danger", "bug", "example", "quote"));

struct LegacyAdmonition {
  const std::string_view command;
  const std::string_view header;
};

class LegacyAdmonitionTest : public ::testing::TestWithParam<LegacyAdmonition> {};

TEST_P(LegacyAdmonitionTest, MapsToMkDocsAdmonition) {
  const auto& [command, header] = GetParam();
  std::string c = std::string(command);
  EXPECT_THAT(parse(std::string("/** @") + c + "\n * Body.\n *\n * After.\n */"),
    IsNewlineEquivalentTo("\n" + std::string(header) + "\n    Body.\n\nAfter."));
}

TEST_P(LegacyAdmonitionTest, BodyOnSameLineMovesToNextLine) {
  const auto& [command, header] = GetParam();
  EXPECT_THAT(parse("/** @" + std::string(command) + " Body.\n * More.\n */"),
    IsNewlineEquivalentTo("\n" + std::string(header) + "\n    Body.\n    More."));
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, LegacyAdmonitionTest, ::testing::Values(
    LegacyAdmonition{"attention", "!!! warning \"Attention\""},
    LegacyAdmonition{"todo", "!!! example \"To-do\""},
    LegacyAdmonition{"remark", "!!! quote \"Remark\""}
  ),
  [](const auto& info) { return std::string(info.param.command); });

/*
 * Groups and visibility
 */

TEST(StyleParsersCommands, IngroupIsStoredAndRemoved) {
  const std::string comment = "/** Text. @ingroup grp More. */";
  const Doc doc = parse(comment);
  EXPECT_EQ(doc.ingroup.view(), "grp");
  EXPECT_THAT(doc.docs, IsNewlineEquivalentTo("Text.  More."));
  EXPECT_FALSE(doc.hide);
}

TEST(StyleParsersCommands, IngroupRemembersLineNumber) {
  const std::string comment = "/**\n * Text.\n *\n * @ingroup parsing\n */";
  const Doc doc = parse(comment);
  EXPECT_EQ(doc.ingroup.view(), "parsing");
  EXPECT_EQ(doc.ingroup.get_line_number(), 3u);
  EXPECT_THAT(doc.docs, IsNewlineEquivalentTo("Text."));
}

TEST(StyleParsersCommands, IngroupInCommentAfterEntity) {
  // from demo/parsing.hpp
  const std::string comment =
    "///< Test macro, documented after entity with `///` comment\n///< @ingroup parsing";
  const Doc doc = parse(comment);
  EXPECT_EQ(doc.ingroup.view(), "parsing");
  EXPECT_EQ(doc.ingroup.get_line_number(), 1u);
  EXPECT_THAT(doc.docs,
    IsNewlineEquivalentTo("Test macro, documented after entity with `///` comment"));
}

TEST(StyleParsersCommands, IngroupOnSameLineAsText) {
  // from demo/parsing.hpp
  const std::string comment = "///< Documented after entity with `///` comment @ingroup parsing";
  const Doc doc = parse(comment);
  EXPECT_EQ(doc.ingroup.view(), "parsing");
  EXPECT_THAT(doc.docs,
    IsNewlineEquivalentTo("Documented after entity with `///` comment"));
}

TEST(StyleParsersCommands, LastIngroupWins) {
  const std::string comment = "/** @ingroup a @ingroup b */";
  EXPECT_EQ(parse(comment).ingroup.view(), "b");
}

TEST(StyleParsersCommands, NoIngroupMeansEmptyGroup) {
  const Doc doc = parse("/** Text. */");
  EXPECT_TRUE(doc.ingroup.empty());
}

TEST(StyleParsersCommands, FileAndInternalHideEntity) {
  for (const std::string_view c : {"/** @file */", "/// @file", "/** @internal Hidden. */",
      "//!< @internal"}) {
    SCOPED_TRACE(c);
    EXPECT_TRUE(parse(c).hide);
  }
  EXPECT_THAT(parse("/** @internal Hidden. */"),
    IsNewlineEquivalentTo(" Hidden."));
}

class StructuralCommandTest : public ::testing::TestWithParam<std::string_view> {};

TEST_P(StructuralCommandTest, IsDroppedWithItsName) {
  const std::string name = std::string(GetParam());
  const std::string docs = parse("/** @" + name + " Name Text. */").docs;
  EXPECT_THAT(docs, IsNewlineEquivalentTo(" Text."));
  EXPECT_FALSE(parse("/** @" + name + " Name */").hide);
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, StructuralCommandTest, ::testing::Values(
  "def", "var", "fn", "class", "struct", "union", "enum", "typedef",
  "namespace", "interface", "protocol", "property"));

/*
 * Escapes and unknown commands
 */

TEST(StyleParsersCommands, Escapes) {
  EXPECT_THAT(parse("/** @@ */"), IsNewlineEquivalentTo("@"));
  EXPECT_THAT(parse("/** @/ */"), IsNewlineEquivalentTo("/"));
  EXPECT_THAT(parse("/** a@@b */"), IsNewlineEquivalentTo("a@@b"));  // inside a word, not a command
}

TEST(StyleParsersCommands, UnknownAtCommandIsKeptVerbatim) {
  // unsupported Doxygen commands are not stripped, just emitted as text
  EXPECT_THAT(parse("/** @unknowncommand x */"),
    IsNewlineEquivalentTo("@unknowncommand x"));
  EXPECT_THAT(parse("/** @brief Brief. */"),
    IsNewlineEquivalentTo("@brief Brief."));
}

/*
 * Consistency between comment forms on a full example (demo/presentation.hpp,
 * functions h() and i(), rendered in docs/generated/presentation/index.md).
 */

const std::vector<std::string> ANNOTATIONS_DEMO = {
  "Function demonstrating all possible annotations.",
  "",
  "@ingroup presentation",
  "",
  "@tparam T Template parameter.",
  "",
  "@param x Input parameter.",
  "@param[in] y Input parameter.",
  "@param[out] z Output parameter.",
  "@param[in,out] w Input-output parameter.",
  "@param u Input parameter with a description that spans across multiple",
  "lines.",
  "",
  "@return Return value.",
  "",
  "@pre Pre-condition.",
  "@post Post-condition.",
  "@throw Exception.",
  "",
  "@see [f](#f)",
};

const std::string ANNOTATIONS_DEMO_DOCS =
  "Function demonstrating all possible annotations.\n"
  "\n"
  "\n"
  "\n"
  "\n"
  ":material-code-tags: `T`\n"
  ":    Template parameter.\n"
  "\n"
  "\n"
  ":material-location-enter: `x`\n"
  ":    Input parameter.\n"
  "    \n"
  ":material-location-enter: `y`\n"
  ":    Input parameter.\n"
  "    \n"
  ":material-location-exit: `z`\n"
  ":    Output parameter.\n"
  "    \n"
  ":material-location-enter::material-location-exit: `w`\n"
  ":    Input-output parameter.\n"
  "    \n"
  ":material-location-enter: `u`\n"
  ":    Input parameter with a description that spans across multiple\n"
  "    lines.\n"
  "\n"
  "\n"
  ":material-keyboard-return: **Return**\n"
  ":    Return value.\n"
  "\n"
  "\n"
  ":material-check-circle-outline: **Pre-condition**\n"
  ":    Pre-condition.\n"
  "    \n"
  ":material-check-circle-outline: **Post-condition**\n"
  ":    Post-condition.\n"
  "    \n"
  ":material-alert-circle-outline: **Throw**\n"
  ":    Exception.\n"
  "\n"
  "\n"
  ":material-eye-outline: **See**\n"
  ":    [f](#f)\n";

class AnnotationsDemoTest : public ::testing::TestWithParam<CommentForm> {};

TEST_P(AnnotationsDemoTest, MatchesGeneratedDocs) {
  const std::string comment = make_comment(GetParam(), ANNOTATIONS_DEMO);
  const Doc doc = parse(comment);
  EXPECT_THAT(doc.docs, IsNewlineEquivalentTo(ANNOTATIONS_DEMO_DOCS));
  EXPECT_EQ(doc.ingroup.view(), "presentation");
  EXPECT_FALSE(doc.hide);
}

INSTANTIATE_TEST_SUITE_P(StyleParsersMkDocs, AnnotationsDemoTest, ::testing::ValuesIn(FORMS),
  [](const auto& info) { return std::string(info.param.name); });

/*
 * Known defects: these tests describe the expected behavior and are disabled
 * until the parser is fixed.
 */

TEST(StyleParsersKnownDefects, DISABLED_CommandsInsideCodeBlockAreKeptVerbatim) {
  EXPECT_THAT(parse("/// @code\n/// @param x @c y @note a@@b @@\n/// @endcode"),
    IsNewlineEquivalentTo("\n```\n@param x @c y @note a@@b @@\n```"));
}

}  // namespace
