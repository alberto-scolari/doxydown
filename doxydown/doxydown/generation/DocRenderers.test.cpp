/**
 * Unit tests for the DocRendererFactory returned by
 * make_doc_renderer(StyleOption::MKDOCS).
 *
 * The factory hands out a DocRenderer bound to a sink_t; the renderer prints
 * entities in MkDocs Material syntax:
 *   - groups and namespaces as definition-list entries with an icon, a link to
 *     "<sanitized name>/index.md" and the brief of their docs,
 *   - the coverage link as a definition-list entry,
 *   - enums as their declaration followed by the full docs,
 *   - typedefs, concepts, macros, variables, operators and functions as a
 *     "## <Caption> Details" section with one "### name" heading (plus anchor)
 *     per entity and an admonition ("!!! kind "decl"") holding the docs,
 *     indented by 4 spaces.
 */
#include <doxydown/generation/DocRenderer.hpp>
#include <doxydown/generation/DocRenderers.hpp>

#include <doxydown/Doc.hpp>
#include <doxydown/Sink.hpp>
#include <doxydown/StyleOption.hpp>
#include <doxydown/entities/ConceptEntity.hpp>
#include <doxydown/entities/EnumEntity.hpp>
#include <doxydown/entities/FileEntity.hpp>
#include <doxydown/entities/FunctionEntity.hpp>
#include <doxydown/entities/FwdList.hpp>
#include <doxydown/entities/FwdRef.hpp>
#include <doxydown/entities/GroupEntity.hpp>
#include <doxydown/entities/MacroEntity.hpp>
#include <doxydown/entities/NamespaceEntity.hpp>
#include <doxydown/entities/OperatorEntity.hpp>
#include <doxydown/entities/TextCoordinates.hpp>
#include <doxydown/entities/TypedefEntity.hpp>
#include <doxydown/entities/VariableEntity.hpp>

#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

// offset and length of `name` inside `decl`
TextCoordinates coords_of(std::string_view decl, std::string_view name) {
  const std::size_t offset = decl.find(name);
  if (offset == std::string_view::npos) {
    throw std::runtime_error("name not in declaration");
  }
  return TextCoordinates{offset, name.size()};
}

class MkDocsRendererTest: public ::testing::Test {
protected:
  std::unique_ptr<DocRendererFactory> factory = make_doc_renderer(StyleOption::MKDOCS);
  std::ostringstream out;
  sink_t sink{out};

  FwdList<FileEntity> files{};
  FwdList<GroupEntity> groups{};
  FwdList<NamespaceEntity> namespaces{};
  FwdList<EnumEntity> enums{};
  FwdList<TypedefEntity> typedefs{};
  FwdList<ConceptEntity> concepts{};
  FwdList<MacroEntity> macros{};
  FwdList<VariableEntity> variables{};
  FwdList<OperatorEntity> operators{};
  FwdList<FunctionEntity> functions{};

  FwdRef<FileEntity> file = *files.emplace_back("a.hpp", std::string{}, 100u);

  DocRenderer& renderer() { return factory->get_renderer(sink); }

  FwdRef<GroupEntity> group(std::string_view name, std::string_view title,
      std::string_view docs) {
    return *groups.emplace_back(name, title, docs);
  }

  FwdRef<NamespaceEntity> ns(std::string_view name, std::string_view docs) {
    const std::string decl = std::format("namespace {}", name);
    return *namespaces.emplace_back(std::string_view{decl}, coords_of(decl, name),
      file, 1u, 1u, Doc{docs}, true, name);
  }

  // entities built from a CodeEntity constructor
  template<typename T> FwdRef<T> code(FwdList<T>& list, std::string_view decl,
      std::string_view name, std::string_view docs) {
    return *list.emplace_back(decl, coords_of(decl, name), file, 1u, 1u, Doc{docs}, true);
  }

  // entities built from a TemplateCodeEntity constructor
  template<typename T> FwdRef<T> tcode(FwdList<T>& list, std::string_view template_decl,
      std::string_view decl, std::string_view name, std::string_view docs) {
    return *list.emplace_back(template_decl, decl, coords_of(decl, name), file,
      1u, 1u, Doc{docs}, true);
  }

  template<typename T> static std::span<const FwdRef<T>> span(const std::vector<FwdRef<T>>& v) {
    return std::span<const FwdRef<T>>{v};
  }
};

// ---------------------------------------------------------------------------
// factory
// ---------------------------------------------------------------------------

TEST(MkDocsFactoryTest, MakesFactory) {
  EXPECT_NE(make_doc_renderer(StyleOption::MKDOCS), nullptr);
}

TEST(MkDocsFactoryTest, ReusesSameRenderer) {
  auto factory = make_doc_renderer(StyleOption::MKDOCS);
  std::ostringstream o1, o2;
  sink_t s1{o1}, s2{o2};
  DocRenderer& r1 = factory->get_renderer(s1);
  DocRenderer& r2 = factory->get_renderer(s2);
  EXPECT_EQ(&r1, &r2);
}

TEST(MkDocsFactoryTest, RendererWritesToLatestSink) {
  auto factory = make_doc_renderer(StyleOption::MKDOCS);
  std::ostringstream o1, o2;
  sink_t s1{o1}, s2{o2};
  factory->get_renderer(s1).print_coverage("one");
  factory->get_renderer(s2).print_coverage("two");
  EXPECT_EQ(o1.str(), ":material-chart-pie: [Code Coverage](one/index.md)\n:    \n\n");
  EXPECT_EQ(o2.str(), ":material-chart-pie: [Code Coverage](two/index.md)\n:    \n\n");
}

TEST(MkDocsFactoryTest, PreviousSinkIsNotModified) {
  // switching to a new sink must not alter the sink given previously
  auto factory = make_doc_renderer(StyleOption::MKDOCS);
  std::ostringstream o1, o2;
  sink_t s1{o1}, s2{o2};
  factory->get_renderer(s1);
  factory->get_renderer(s2);
  s1.print("x");
  EXPECT_EQ(o1.str(), "x");
  EXPECT_EQ(o2.str(), "");
}

TEST(MkDocsFactoryTest, PreviousSinkMayBeDestroyed) {
  // like MarkdownGenerator::render_entity(): one short-lived sink per file
  auto factory = make_doc_renderer(StyleOption::MKDOCS);
  std::ostringstream o1, o2;
  {
    auto s1 = std::make_unique<sink_t>(o1);
    factory->get_renderer(*s1).print_coverage("one");
  }
  auto s2 = std::make_unique<sink_t>(o2);
  factory->get_renderer(*s2).print_coverage("two");
  EXPECT_EQ(o2.str(), ":material-chart-pie: [Code Coverage](two/index.md)\n:    \n\n");
}

// ---------------------------------------------------------------------------
// groups, namespaces, coverage
// ---------------------------------------------------------------------------

TEST_F(MkDocsRendererTest, Groups) {
  std::vector<FwdRef<GroupEntity>> v{
    group("core", "Core Utilities", "Core helpers. More details."),
    group("io", "Input/Output", "Reads files.\nAnd writes them."),
  };
  renderer().render_groups(span(v));
  EXPECT_EQ(out.str(),
    ":material-format-section: [Core Utilities](core/index.md)\n:   Core helpers.\n\n"
    ":material-format-section: [Input/Output](io/index.md)\n:   Reads files.\n\n");
}

TEST_F(MkDocsRendererTest, GroupBriefIsJoinedOnOneLine) {
  std::vector<FwdRef<GroupEntity>> v{group("g", "G", "A brief\n  spanning lines. More.")};
  renderer().render_groups(span(v));
  EXPECT_EQ(out.str(),
    ":material-format-section: [G](g/index.md)\n:   A brief spanning lines.\n\n");
}

TEST_F(MkDocsRendererTest, GroupWithoutDocs) {
  std::vector<FwdRef<GroupEntity>> v{group("g", "G", "")};
  renderer().render_groups(span(v));
  EXPECT_EQ(out.str(), ":material-format-section: [G](g/index.md)\n:   \n\n");
}

TEST_F(MkDocsRendererTest, Namespaces) {
  std::vector<FwdRef<NamespaceEntity>> v{
    ns("util", "Utilities. Details."),
    ns("a::b", "Nested namespace."),
  };
  renderer().render_ns(span(v));
  // namespaces are not Titled: the name is used as title
  EXPECT_EQ(out.str(),
    ":material-package: [util](util/index.md)\n:   Utilities.\n\n"
    ":material-package: [a::b](a_u003a_u003ab/index.md)\n:   Nested namespace.\n\n");
}

TEST_F(MkDocsRendererTest, EmptySpansPrintNothing) {
  renderer().render_groups({});
  renderer().render_ns({});
  renderer().render_enums({});
  EXPECT_EQ(out.str(), "");
}

TEST_F(MkDocsRendererTest, Coverage) {
  renderer().print_coverage("coverage");
  EXPECT_EQ(out.str(), ":material-chart-pie: [Code Coverage](coverage/index.md)\n:    \n\n");
}

// ---------------------------------------------------------------------------
// enums
// ---------------------------------------------------------------------------

TEST_F(MkDocsRendererTest, Enums) {
  std::vector<FwdRef<EnumEntity>> v{
    code(enums, "enum class Color", "Color", "Colors. With details."),
    code(enums, "enum Flags : int", "Flags", ""),
  };
  renderer().render_enums(span(v));
  // the full docs are printed, not just the brief
  EXPECT_EQ(out.str(),
    "`enum class Color`\n:   Colors. With details.\n\n"
    "`enum Flags : int`\n:   \n\n");
}

// ---------------------------------------------------------------------------
// details
// ---------------------------------------------------------------------------

TEST_F(MkDocsRendererTest, FunctionDetails) {
  std::vector<FwdRef<FunctionEntity>> v{
    tcode(functions, "", "int f(int x)", "f", "Computes f."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Function Details\n\n"
    "### f<a name=\"f\"></a>\n\n"
    "!!! function \"int f(int x)\"\n"
    "    \n"
    "    Computes f.\n"
    "    \n\n");
}

TEST_F(MkDocsRendererTest, DetailDocsAreIndented) {
  std::vector<FwdRef<FunctionEntity>> v{
    tcode(functions, "", "void g()", "g", "First line.\nSecond line.\n\nNew paragraph."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Function Details\n\n"
    "### g<a name=\"g\"></a>\n\n"
    "!!! function \"void g()\"\n"
    "    \n"
    "    First line.\n"
    "    Second line.\n"
    "    \n"
    "    New paragraph.\n"
    "    \n\n");
}

TEST_F(MkDocsRendererTest, DetailDeclIsOneEscapedLine) {
  std::vector<FwdRef<FunctionEntity>> v{
    tcode(functions, "template<typename T>", "const char* h(T a,\n    T b)", "h", "H."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Function Details\n\n"
    "### h<a name=\"h\"></a>\n\n"
    "!!! function \"template&lt;typename T&gt; const char&#42; h(T a, T b)\"\n"
    "    \n"
    "    H.\n"
    "    \n\n");
}

TEST_F(MkDocsRendererTest, OverloadsShareOneHeading) {
  std::vector<FwdRef<FunctionEntity>> v{
    tcode(functions, "", "int f(int x)", "f", "Int."),
    tcode(functions, "", "double f(double x)", "f", "Double."),
    tcode(functions, "", "void g()", "g", "G."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Function Details\n\n"
    "### f<a name=\"f\"></a>\n\n"
    "!!! function \"int f(int x)\"\n    \n    Int.\n    \n\n"
    "!!! function \"double f(double x)\"\n    \n    Double.\n    \n\n"
    "### g<a name=\"g\"></a>\n\n"
    "!!! function \"void g()\"\n    \n    G.\n    \n\n");
}

TEST_F(MkDocsRendererTest, OperatorDetails) {
  std::vector<FwdRef<OperatorEntity>> v{
    tcode(operators, "", "bool operator==(const A& a, const A& b)", "operator==", "Equal."),
    tcode(operators, "", "bool operator==(const A& a, int b)", "operator==", "Equal int."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Operator Details\n\n"
    "### operator==<a name=\"operator_u003d_u003d\"></a>\n\n"
    "!!! function \"bool operator==(const A&amp; a, const A&amp; b)\"\n    \n    Equal.\n    \n\n"
    "!!! function \"bool operator==(const A&amp; a, int b)\"\n    \n    Equal int.\n    \n\n");
}

TEST_F(MkDocsRendererTest, VariableDetails) {
  std::vector<FwdRef<VariableEntity>> v{
    tcode(variables, "", "int counter = 0", "counter", "A counter."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Variable Details\n\n"
    "### counter<a name=\"counter\"></a>\n\n"
    "!!! variable \"int counter = 0\"\n    \n    A counter.\n    \n\n");
}

TEST_F(MkDocsRendererTest, MacroDetails) {
  std::vector<FwdRef<MacroEntity>> v{
    code(macros, "#define MAX(a, b) ((a) > (b) ? (a) : (b))", "MAX", "Maximum."),
    // a redefinition shares the heading
    code(macros, "#define MAX(a, b) (a)", "MAX", "Redefined."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Macro Details\n\n"
    "### MAX<a name=\"MAX\"></a>\n\n"
    "!!! macro \"#define MAX(a, b) ((a) &gt; (b) ? (a) : (b))\"\n    \n    Maximum.\n    \n\n"
    "!!! macro \"#define MAX(a, b) (a)\"\n    \n    Redefined.\n    \n\n");
}

TEST_F(MkDocsRendererTest, TypedefDetailsRepeatHeading) {
  // typedefs always get their own heading, even with the same name
  std::vector<FwdRef<TypedefEntity>> v{
    tcode(typedefs, "", "using Id = int", "Id", "An id."),
    tcode(typedefs, "", "using Id = long", "Id", "Another id."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Type Alias Details\n\n"
    "### Id<a name=\"Id\"></a>\n\n"
    "!!! typedef \"using Id = int\"\n    \n    An id.\n    \n\n"
    "### Id<a name=\"Id\"></a>\n\n"
    "!!! typedef \"using Id = long\"\n    \n    Another id.\n    \n\n");
}

TEST_F(MkDocsRendererTest, ConceptDetails) {
  std::vector<FwdRef<ConceptEntity>> v{
    tcode(concepts, "template<typename T>", "concept Small = sizeof(T) < 4", "Small", "Small types."),
  };
  renderer().render_details(span(v));
  EXPECT_EQ(out.str(),
    "## Concept Details\n\n"
    "### Small<a name=\"Small\"></a>\n\n"
    "!!! concept \"template&lt;typename T&gt; concept Small = sizeof(T) &lt; 4\"\n"
    "    \n    Small types.\n    \n\n");
}

TEST_F(MkDocsRendererTest, DetailsWithoutEntitiesPrintOnlyCaption) {
  renderer().render_details(std::span<const FwdRef<FunctionEntity>>{});
  EXPECT_EQ(out.str(), "## Function Details\n\n");
}

TEST_F(MkDocsRendererTest, SectionsAreAppended) {
  std::vector<FwdRef<GroupEntity>> g{group("g", "G", "Group.")};
  std::vector<FwdRef<VariableEntity>> v{tcode(variables, "", "int x", "x", "X.")};
  DocRenderer& r = renderer();
  r.render_groups(span(g));
  r.print_coverage("cov");
  r.render_details(span(v));
  EXPECT_EQ(out.str(),
    ":material-format-section: [G](g/index.md)\n:   Group.\n\n"
    ":material-chart-pie: [Code Coverage](cov/index.md)\n:    \n\n"
    "## Variable Details\n\n"
    "### x<a name=\"x\"></a>\n\n"
    "!!! variable \"int x\"\n    \n    X.\n    \n\n");
}

} // namespace
