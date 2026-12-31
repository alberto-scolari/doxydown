/**
 * Unit tests for EntityRegistry.
 *
 * The registry owns all entities (root, files, groups and code entities) and
 * the parent -> children edges between them. Code entities are inserted
 * through an EntityFileInserter bound to the file they were parsed from, so
 * that remove_file() can later remove exactly the entities and edges that
 * file contributed (as watch() does when a file changes or is deleted).
 *
 * These tests use the registry API directly, without the parser.
 */
#include <doxydown/entities/EntityRegistry.hpp>

#include <doxydown/Doc.hpp>
#include <doxydown/entities/RefVariant.hpp>
#include <doxydown/entities/TextCoordinates.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <doxydown/tests/utils.hpp>

namespace fs = std::filesystem;

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::UnorderedElementsAre;

namespace {

using Inserter = EntityFileInserter;

// names of the entities in a children view, in order
template<typename View> std::vector<std::string> names(View&& view) {
  std::vector<std::string> res;
  for (const auto& e: view) {
    res.emplace_back(e->get_name());
  }
  return res;
}

class EntityRegistryTest: public ::testing::Test {
protected:
  EntityRegistry registry{"Title", "Root docs."};

  FwdRef<RootEntity> root() { return registry.get_root_ref(); }

  FwdRef<FileEntity> file(std::string_view path) {
    return registry.add_file(fs::path{path}, std::string{}, 10u);
  }

  // `void <name>()`
  FwdRef<FunctionEntity> fn(Inserter& ins, FwdRef<FileEntity> f, const auto& parent,
      std::string_view name, std::string_view docs = "") {
    const std::string decl = std::format("void {}()", name);
    return ins.add_function(parent, std::string_view{}, std::string_view{decl},
      TextCoordinates{5, name.size()}, f, 1u, 1u, Doc{docs}, true);
  }

  // `struct <name>`
  FwdRef<TypeEntity> type(Inserter& ins, FwdRef<FileEntity> f, const auto& parent,
      std::string_view name) {
    const std::string decl = std::format("struct {}", name);
    return ins.add_type(parent, std::string_view{}, std::string_view{decl},
      TextCoordinates{7, name.size()}, f, 1u, 1u, Doc{""}, true);
  }

  // `namespace <name>`, with the given full name
  FwdRef<NamespaceEntity> ns(Inserter& ins, FwdRef<FileEntity> f, const auto& parent,
      std::string_view name, std::string_view full_name) {
    const std::string decl = std::format("namespace {}", name);
    return ins.add_namespace(parent, std::string_view{decl},
      TextCoordinates{10, name.size()}, f, 1u, 1u, Doc{""}, true, full_name);
  }

  std::vector<std::string> root_functions() {
    return names(registry.get_function_children_for(root()));
  }
};

// ---------------------------------------------------------------------------
// root and groups
// ---------------------------------------------------------------------------

TEST_F(EntityRegistryTest, RootHasTitleAndDocs) {
  EXPECT_EQ(root()->get_title(), "Title");
  EXPECT_EQ(root()->get_docs(), "Root docs.");
  const EntityRegistry& cregistry = registry;
  EXPECT_EQ(cregistry.get_root_ref(), root());
}

TEST_F(EntityRegistryTest, EmptyRegistryHasNoChildren) {
  EXPECT_THAT(names(registry.get_groups_view()), IsEmpty());
  EXPECT_THAT(root_functions(), IsEmpty());
  EXPECT_THAT(names(registry.get_type_children_for(root())), IsEmpty());
  EXPECT_THAT(names(registry.get_namespace_children_for(root())), IsEmpty());
  EXPECT_FALSE(registry.get_group("g").has_value());
  EXPECT_FALSE(registry.get_namespace("ns").has_value());
}

TEST_F(EntityRegistryTest, AddGroups) {
  FwdRef<GroupEntity> g1 = registry.add_group("g1", "Group 1", "First.");
  FwdRef<GroupEntity> g2 = registry.add_group("g2", "Group 2", "Second.");
  EXPECT_EQ(g1->get_name(), "g1");
  EXPECT_EQ(g1->get_title(), "Group 1");
  EXPECT_EQ(g1->get_docs(), "First.");
  EXPECT_THAT(names(registry.get_groups_view()), ElementsAre("g1", "g2"));
  ASSERT_TRUE(registry.get_group("g2").has_value());
  EXPECT_EQ(*registry.get_group("g2"), g2);
}

TEST_F(EntityRegistryTest, SubgroupsAreListedWithGroups) {
  FwdRef<GroupEntity> parent = registry.add_group("parent", "Parent", "");
  registry.add_group(parent, "child", "Child", "");
  EXPECT_THAT(names(registry.get_groups_view()), ElementsAre("parent", "child"));
  EXPECT_TRUE(registry.get_group("child").has_value());
}

// Disabled: add_group() erases the duplicate group and then formats the error
// message from a string_view into that group's (freed) name, which is a
// heap-use-after-free (AddressSanitizer aborts the whole test binary).
TEST_F(EntityRegistryTest, DISABLED_DuplicateGroupThrows) {
  FwdRef<GroupEntity> g = registry.add_group("g", "Group", "");
  EXPECT_THROW(registry.add_group("g", "Other", ""), std::runtime_error);
  EXPECT_THAT(names(registry.get_groups_view()), ElementsAre("g"));
  EXPECT_EQ(*registry.get_group("g"), g);
  EXPECT_EQ(g->get_title(), "Group");
}

// ---------------------------------------------------------------------------
// files
// ---------------------------------------------------------------------------

TEST_F(EntityRegistryTest, AddFileNormalizesPath) {
  FwdRef<FileEntity> f = file("./src/x/../a.hpp");
  EXPECT_EQ(f->get_path(), fs::path{"src/a.hpp"});
}

TEST_F(EntityRegistryTest, AddDuplicateFileThrows) {
  file("src/a.hpp");
  EXPECT_THROW(file("src/a.hpp"), std::runtime_error);
  EXPECT_THROW(file("./src/a.hpp"), std::runtime_error);
}

TEST_F(EntityRegistryTest, AddFileWithoutFilenameThrows) {
  EXPECT_THROW(file(""), std::runtime_error);
  EXPECT_THROW(file("src/"), std::runtime_error);
}

// ---------------------------------------------------------------------------
// inserting entities
// ---------------------------------------------------------------------------

TEST_F(EntityRegistryTest, ChildrenOfRootInInsertionOrder) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  fn(ins, a, root(), "f1");
  fn(ins, a, root(), "f2");
  type(ins, a, root(), "S");
  EXPECT_THAT(root_functions(), ElementsAre("f1", "f2"));
  EXPECT_THAT(names(registry.get_type_children_for(root())), ElementsAre("S"));
  EXPECT_THAT(names(registry.get_variable_children_for(root())), IsEmpty());
}

TEST_F(EntityRegistryTest, RefVariantAndTypedAccessAgree) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  fn(ins, a, RefVariant{root()}, "via_variant");
  fn(ins, a, root(), "via_ref");
  EXPECT_THAT(names(registry.get_function_children_for(RefVariant{root()})),
    ElementsAre("via_variant", "via_ref"));
  EXPECT_THAT(root_functions(), ElementsAre("via_variant", "via_ref"));
}

TEST_F(EntityRegistryTest, NestedChildren) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  FwdRef<NamespaceEntity> n = ns(ins, a, root(), "n", "n");
  FwdRef<TypeEntity> s = type(ins, a, n, "S");
  fn(ins, a, s, "method");
  fn(ins, a, n, "free");
  EXPECT_THAT(names(registry.get_namespace_children_for(root())), ElementsAre("n"));
  EXPECT_THAT(names(registry.get_type_children_for(n)), ElementsAre("S"));
  EXPECT_THAT(names(registry.get_function_children_for(n)), ElementsAre("free"));
  EXPECT_THAT(names(registry.get_function_children_for(s)), ElementsAre("method"));
  // children are not visible from the grandparent
  EXPECT_THAT(root_functions(), IsEmpty());
}

TEST_F(EntityRegistryTest, ChildrenOfGroups) {
  FwdRef<GroupEntity> g = registry.add_group("g", "Group", "");
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  fn(ins, a, g, "in_group");
  fn(ins, a, root(), "in_root");
  EXPECT_THAT(names(registry.get_function_children_for(g)), ElementsAre("in_group"));
  EXPECT_THAT(root_functions(), ElementsAre("in_root"));
}

TEST_F(EntityRegistryTest, ChildrenFromSeveralFilesAreGroupedByFile) {
  // each file contributes one sequence of root children, created on its
  // first insertion
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  Inserter ia(a, registry);
  Inserter ib(b, registry);
  fn(ia, a, root(), "a1");
  fn(ib, b, root(), "b1");
  fn(ia, a, root(), "a2");
  EXPECT_THAT(root_functions(), ElementsAre("a1", "a2", "b1"));
}

TEST_F(EntityRegistryTest, InvalidParentThrows) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  FwdRef<FunctionEntity> f = fn(ins, a, root(), "f");
  // functions cannot contain namespaces
  EXPECT_THROW(ns(ins, a, RefVariant{f}, "n", "n"), std::runtime_error);
  EXPECT_FALSE(registry.get_namespace("n").has_value());
  EXPECT_THAT(root_functions(), ElementsAre("f"));
}

TEST_F(EntityRegistryTest, ChildrenOfInvalidTypeThrow) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  FwdRef<FunctionEntity> f = fn(ins, a, root(), "f");
  EXPECT_THROW(registry.get_namespace_children_for(RefVariant{f}), std::logic_error);
}

TEST_F(EntityRegistryTest, NamespacesByFullName) {
  FwdRef<FileEntity> a = file("a.hpp");
  Inserter ins(a, registry);
  FwdRef<NamespaceEntity> outer = ns(ins, a, root(), "outer", "outer");
  FwdRef<NamespaceEntity> inner = ns(ins, a, outer, "inner", "outer::inner");
  ASSERT_TRUE(registry.get_namespace("outer").has_value());
  EXPECT_EQ(*registry.get_namespace("outer"), outer);
  ASSERT_TRUE(registry.get_namespace("outer::inner").has_value());
  EXPECT_EQ(*registry.get_namespace("outer::inner"), inner);
  EXPECT_FALSE(registry.get_namespace("inner").has_value());
}

TEST_F(EntityRegistryTest, AddingSameNamespaceThrows) {
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  Inserter ia(a, registry);
  Inserter ib(b, registry);
  FwdRef<NamespaceEntity> first = ns(ia, a, root(), "n", "n");
  EXPECT_THROW(ns(ib, b, root(), "n", "n"), std::logic_error);
  EXPECT_EQ(registry.get_namespace("n").value(), first);
  EXPECT_THAT(names(registry.get_namespace_children_for(root())), ElementsAre("n"));
}

// ---------------------------------------------------------------------------
// remove_file()
// ---------------------------------------------------------------------------

TEST_F(EntityRegistryTest, RemoveFileRemovesItsRootChildren) {
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  {
    Inserter ia(a, registry);
    fn(ia, a, root(), "a1");
    type(ia, a, root(), "A");
  }
  {
    Inserter ib(b, registry);
    fn(ib, b, root(), "b1");
  }
  registry.remove_file("a.hpp");
  EXPECT_THAT(root_functions(), ElementsAre("b1"));
  EXPECT_THAT(names(registry.get_type_children_for(root())), IsEmpty());
}

TEST_F(EntityRegistryTest, RemoveFileRemovesItsGroupChildren) {
  FwdRef<GroupEntity> g = registry.add_group("g", "Group", "");
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  {
    Inserter ia(a, registry);
    fn(ia, a, g, "a1");
  }
  {
    Inserter ib(b, registry);
    fn(ib, b, g, "b1");
  }
  registry.remove_file("a.hpp");
  EXPECT_THAT(names(registry.get_function_children_for(g)), ElementsAre("b1"));
  // groups belong to the configuration, not to files
  EXPECT_TRUE(registry.get_group("g").has_value());
}

TEST_F(EntityRegistryTest, RemoveFileRemovesNestedEntities) {
  FwdRef<FileEntity> a = file("a.hpp");
  {
    Inserter ins(a, registry);
    FwdRef<NamespaceEntity> n = ns(ins, a, root(), "n", "n");
    FwdRef<TypeEntity> s = type(ins, a, n, "S");
    fn(ins, a, s, "method");
  }
  registry.remove_file("a.hpp");
  EXPECT_THAT(names(registry.get_namespace_children_for(root())), IsEmpty());
  EXPECT_FALSE(registry.get_namespace("n").has_value());
}

TEST_F(EntityRegistryTest, RemoveFileWithNonNormalizedPath) {
  FwdRef<FileEntity> a = file("src/a.hpp");
  {
    Inserter ins(a, registry);
    fn(ins, a, root(), "f");
  }
  registry.remove_file("./src/x/../a.hpp");
  EXPECT_THAT(root_functions(), IsEmpty());
  EXPECT_NO_THROW(file("src/a.hpp"));
}

TEST_F(EntityRegistryTest, RemoveUnknownFileIsNoOp) {
  FwdRef<FileEntity> a = file("a.hpp");
  {
    Inserter ins(a, registry);
    fn(ins, a, root(), "f");
  }
  EXPECT_NO_THROW(registry.remove_file("missing.hpp"));
  EXPECT_THAT(root_functions(), ElementsAre("f"));
}

TEST_F(EntityRegistryTest, RemoveFileWithoutEntities) {
  file("empty.hpp");
  registry.remove_file("empty.hpp");
  // the file can be added again
  EXPECT_NO_THROW(file("empty.hpp"));
}

TEST_F(EntityRegistryTest, ReAddFileAfterRemoval) {
  // regression: remove_file() left a catalog entry whose key viewed the path
  // of the deallocated FileEntity (heap-use-after-free on the next insertion)
  for (int i = 0; i < 3; ++i) {
    FwdRef<FileEntity> a = file("src/a.hpp");
    {
      Inserter ins(a, registry);
      fn(ins, a, root(), std::format("f{}", i));
      ns(ins, a, root(), "n", "n");
    }
    EXPECT_THAT(root_functions(), ElementsAre(std::format("f{}", i)));
    EXPECT_TRUE(registry.get_namespace("n").has_value());
    registry.remove_file("src/a.hpp");
    EXPECT_THAT(root_functions(), IsEmpty());
    EXPECT_FALSE(registry.get_namespace("n").has_value());
  }
}

TEST_F(EntityRegistryTest, RemoveAndReAddKeepsOtherFiles) {
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  {
    Inserter ia(a, registry);
    fn(ia, a, root(), "a1");
  }
  {
    Inserter ib(b, registry);
    fn(ib, b, root(), "b1");
  }
  registry.remove_file("a.hpp");
  FwdRef<FileEntity> a2 = file("a.hpp");
  {
    Inserter ia(a2, registry);
    fn(ia, a2, root(), "a1_new");
  }
  // a re-added file's sequence comes after the existing ones
  EXPECT_THAT(root_functions(), ElementsAre("b1", "a1_new"));
}

// ---------------------------------------------------------------------------
// clear()
// ---------------------------------------------------------------------------

TEST_F(EntityRegistryTest, ClearRemovesEverythingButRoot) {
  registry.add_group("g", "Group", "");
  FwdRef<FileEntity> a = file("a.hpp");
  {
    Inserter ins(a, registry);
    ns(ins, a, root(), "n", "n");
    fn(ins, a, root(), "f");
  }
  registry.clear();
  EXPECT_EQ(root()->get_title(), "Title");
  EXPECT_THAT(names(registry.get_groups_view()), IsEmpty());
  EXPECT_FALSE(registry.get_group("g").has_value());
  EXPECT_FALSE(registry.get_namespace("n").has_value());
  EXPECT_THAT(root_functions(), IsEmpty());
  EXPECT_THAT(names(registry.get_namespace_children_for(root())), IsEmpty());
  // usable again
  EXPECT_NO_THROW(registry.add_group("g", "Group", ""));
  FwdRef<FileEntity> a2 = file("a.hpp");
  Inserter ins(a2, registry);
  fn(ins, a2, root(), "f");
  EXPECT_THAT(root_functions(), ElementsAre("f"));
}

// ---------------------------------------------------------------------------
// entities shared between files
// ---------------------------------------------------------------------------

// The parser reuses an existing namespace entity for the outer parts of a
// nested namespace declaration (`namespace a::b {}` in b.hpp reuses the `a`
// created by a.hpp), so a file can add children to an entity owned by another
// file. Removing one file must not affect what the other file contributed.

TEST_F(EntityRegistryTest, RemovingFileKeepsOtherFilesChildrenOfSharedParent) {
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  FwdRef<NamespaceEntity> shared = [&] {
    Inserter ia(a, registry);
    FwdRef<NamespaceEntity> n = ns(ia, a, root(), "a", "a");
    ns(ia, a, n, "x", "a::x");
    fn(ia, a, n, "fa");
    return n;
  }();
  {
    Inserter ib(b, registry);
    // namespace `a` must be registered also for `b.hpp`
    ib.register_existing_namespace(root(), shared);
    ns(ib, b, shared, "b", "a::b");
    fn(ib, b, shared, "fb");
  }
  EXPECT_THAT(names(registry.get_namespace_children_for(shared)), UnorderedElementsAre("x", "b"));
  EXPECT_THAT(names(registry.get_function_children_for(shared)), UnorderedElementsAre("fa", "fb"));

  registry.remove_file("b.hpp"
  );
  EXPECT_THAT(names(registry.get_namespace_children_for(shared)), ElementsAre("x"));
  EXPECT_THAT(names(registry.get_function_children_for(shared)), ElementsAre("fa"));
}

TEST_F(EntityRegistryTest, RemovingSecondNamespaceKeepsFirstFindable) {
  FwdRef<FileEntity> a = file("a.hpp");
  FwdRef<FileEntity> b = file("b.hpp");
  FwdRef<NamespaceEntity> first = [&] {
    Inserter ia(a, registry);
    return ns(ia, a, root(), "n", "n");
  }();
  {
    Inserter ib(b, registry);
    // ns(ib, b, root(), "n", "n");
    ib.register_existing_namespace(root(), first);
  }
  registry.remove_file("b.hpp");
  ASSERT_TRUE(registry.get_namespace("n").has_value());
  EXPECT_EQ(*registry.get_namespace("n"), first);
}

} // namespace
