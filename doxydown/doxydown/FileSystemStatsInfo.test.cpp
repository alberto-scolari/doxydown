/**
 * Unit tests for FileSystemStatsInfo.
 *
 * FileSystemStatsInfo tracks a set of files (as FwdRef<FileEntity>) and the
 * directory hierarchy that contains them. Every directory that (transitively)
 * contains a tracked file is associated with a DirInfo holding:
 *   - the tracked files stored directly inside it,
 *   - the sub-directories stored directly inside it,
 *   - a LineStats with the aggregated coverage counts (filled externally).
 *
 * The root of the hierarchy is DEF_ROOT_PATH ("./"): files without a parent
 * directory are stored there, and top-level directories are its sub-dirs.
 */
#include <doxydown/FileSystemStatsInfo.hpp>
#include <doxydown/FileUtils.hpp>
#include <doxydown/Utils.hpp>
#include <doxydown/entities/FileEntity.hpp>
#include <doxydown/entities/FwdList.hpp>
#include <doxydown/entities/FwdRef.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::UnorderedElementsAre;

namespace {

class FileSystemStatsInfoTest: public ::testing::Test {
protected:
  // owns the FileEntity objects, like EntityRegistry does
  FwdList<FileEntity> entities{};
  FileSystemStatsInfo fsinfo;

  // creates a FileEntity for `path` without adding it to fsinfo
  FwdRef<FileEntity> make_file(const fs::path& path, std::uint32_t num_lines = 10) {
    return *entities.emplace_back(path.lexically_normal(), std::string{}, num_lines);
  }

  // creates a FileEntity for `path` and adds it to fsinfo
  FwdRef<FileEntity> add(const fs::path& path, std::uint32_t num_lines = 10) {
    FwdRef<FileEntity> fe = make_file(path, num_lines);
    fsinfo.add_file(path, fe);
    return fe;
  }

  // the DirInfo of `path`, failing the test if it does not exist
  const FileSystemStatsInfo::DirInfo& dir(const fs::path& path) const {
    auto opt = fsinfo.lookup_dir(path);
    if (not opt) {
      throw std::runtime_error("directory not tracked: " + path.string());
    }
    return opt->get();
  }

  bool has_dir(const fs::path& path) const {
    return fsinfo.lookup_dir(path).has_value();
  }

  // names of the sub-directories of `path`, as plain strings
  std::set<std::string> subdirs(const fs::path& path) const {
    std::set<std::string> res;
    for (const path_ref& p: dir(path).subdirs) {
      res.insert(p.path().string());
    }
    return res;
  }

  // paths of the files stored in `path`, as plain strings
  std::set<std::string> files(const fs::path& path) const {
    std::set<std::string> res;
    for (const FwdRef<FileEntity>& f: dir(path).files) {
      res.insert(f->get_path().string());
    }
    return res;
  }
};

// ---------------------------------------------------------------------------
// empty state
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, EmptyHasNoFilesNorDirs) {
  EXPECT_FALSE(fsinfo.contains("a.cpp"));
  EXPECT_FALSE(fsinfo.lookup_file(fs::path{"a.cpp"}).has_value());
  EXPECT_FALSE(has_dir(DEF_ROOT_PATH));
}

TEST_F(FileSystemStatsInfoTest, DirStackControllerThrowsWithoutRoot) {
  DirStackController controller{fsinfo};
  EXPECT_THROW(controller.make_init(), std::runtime_error);
}

// ---------------------------------------------------------------------------
// add_file(): hierarchy construction
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, TopLevelFileGoesIntoRoot) {
  FwdRef<FileEntity> fe = add("a.cpp");

  ASSERT_TRUE(has_dir(DEF_ROOT_PATH));
  EXPECT_THAT(files(DEF_ROOT_PATH), ElementsAre("a.cpp"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), IsEmpty());
  EXPECT_TRUE(dir(DEF_ROOT_PATH).files.contains(fe));
}

TEST_F(FileSystemStatsInfoTest, NestedFileCreatesWholeChain) {
  FwdRef<FileEntity> fe = add("src/core/a.cpp");

  ASSERT_TRUE(has_dir("src/core"));
  ASSERT_TRUE(has_dir("src"));
  ASSERT_TRUE(has_dir(DEF_ROOT_PATH));

  // the file is stored only in its direct parent
  EXPECT_THAT(files("src/core"), ElementsAre("src/core/a.cpp"));
  EXPECT_TRUE(dir("src/core").files.contains(fe));
  EXPECT_THAT(files("src"), IsEmpty());
  EXPECT_THAT(files(DEF_ROOT_PATH), IsEmpty());

  // every dir lists only its direct children
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre("src"));
  EXPECT_THAT(subdirs("src"), ElementsAre("src/core"));
  EXPECT_THAT(subdirs("src/core"), IsEmpty());
}

TEST_F(FileSystemStatsInfoTest, SiblingFilesShareDirectory) {
  add("src/a.cpp");
  add("src/b.cpp");

  EXPECT_THAT(files("src"), UnorderedElementsAre("src/a.cpp", "src/b.cpp"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre("src"));
}

TEST_F(FileSystemStatsInfoTest, MixedHierarchy) {
  add("main.cpp");
  add("src/a.cpp");
  add("src/x/b.cpp");
  add("src/y/c.cpp");
  add("include/d.hpp");

  EXPECT_THAT(files(DEF_ROOT_PATH), ElementsAre("main.cpp"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), UnorderedElementsAre("src", "include"));
  EXPECT_THAT(files("src"), ElementsAre("src/a.cpp"));
  EXPECT_THAT(subdirs("src"), UnorderedElementsAre("src/x", "src/y"));
  EXPECT_THAT(files("src/x"), ElementsAre("src/x/b.cpp"));
  EXPECT_THAT(files("src/y"), ElementsAre("src/y/c.cpp"));
  EXPECT_THAT(files("include"), ElementsAre("include/d.hpp"));
  EXPECT_THAT(subdirs("include"), IsEmpty());
}

TEST_F(FileSystemStatsInfoTest, SubdirRefsPointToTrackedDirs) {
  add("a/b/c/f.cpp");

  // every path_ref in subdirs must resolve to a tracked DirInfo
  std::vector<fs::path> to_visit{DEF_ROOT_PATH};
  std::size_t visited = 0;
  while (not to_visit.empty()) {
    fs::path p = to_visit.back();
    to_visit.pop_back();
    ++visited;
    for (const path_ref& sd: dir(p).subdirs) {
      ASSERT_TRUE(has_dir(sd.path())) << sd.path();
      to_visit.push_back(sd.path());
    }
  }
  EXPECT_EQ(visited, 4u); // ./, a, a/b, a/b/c
}

TEST_F(FileSystemStatsInfoTest, NonNormalizedPathIsNormalized) {
  add("src/./x/../a.cpp");

  EXPECT_TRUE(has_dir("src"));
  EXPECT_FALSE(has_dir("src/x"));
  EXPECT_THAT(files("src"), ElementsAre("src/a.cpp"));
  EXPECT_TRUE(fsinfo.contains("src/a.cpp"));
}

TEST_F(FileSystemStatsInfoTest, NewDirsHaveZeroStats) {
  add("src/a.cpp");
  EXPECT_EQ(dir("src").stats.included_lines, 0u);
  EXPECT_EQ(dir("src").stats.covered_lines, 0u);
  EXPECT_EQ(dir(DEF_ROOT_PATH).stats.included_lines, 0u);
  EXPECT_EQ(dir(DEF_ROOT_PATH).stats.covered_lines, 0u);
}

TEST_F(FileSystemStatsInfoTest, AddingFileKeepsExistingStats) {
  add("src/a.cpp");
  fsinfo.lookup_dir(fs::path{"src"})->get().stats.included_lines = 7;
  add("src/b.cpp");
  EXPECT_EQ(dir("src").stats.included_lines, 7u);
}

// ---------------------------------------------------------------------------
// add_file(): errors
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, AddEmptyPathThrows) {
  FwdRef<FileEntity> fe = make_file("a.cpp");
  EXPECT_THROW(fsinfo.add_file(fs::path{}, fe), std::runtime_error);
  EXPECT_FALSE(fsinfo.contains("a.cpp"));
}

TEST_F(FileSystemStatsInfoTest, AddPathWithoutFilenameThrows) {
  FwdRef<FileEntity> fe = make_file("src/");
  EXPECT_THROW(fsinfo.add_file(fs::path{"src/"}, fe), std::runtime_error);
  EXPECT_FALSE(has_dir("src"));
}

TEST_F(FileSystemStatsInfoTest, AddAbsolutePathThrows) {
  // the hierarchy is relative to DEF_ROOT_PATH: absolute paths are rejected
  // (they used to loop forever, since path("/").parent_path() == "/")
  const fs::path abs = fs::current_path() / "src" / "a.cpp";
  FwdRef<FileEntity> fe = make_file(abs);
  EXPECT_THROW(fsinfo.add_file(abs, fe), std::runtime_error);
  EXPECT_FALSE(fsinfo.contains(abs));
  EXPECT_FALSE(has_dir(DEF_ROOT_PATH));
  EXPECT_FALSE(has_dir(abs.parent_path()));
}

TEST_F(FileSystemStatsInfoTest, AddPathAboveRootIsAccepted) {
  // relative paths leaving the working directory are fine
  add("../other/a.cpp");
  EXPECT_THAT(files("../other"), ElementsAre("../other/a.cpp"));
  EXPECT_THAT(subdirs(".."), ElementsAre("../other"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre(".."));
  fsinfo.remove_file("../other/a.cpp");
  EXPECT_FALSE(has_dir(".."));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), IsEmpty());
}

TEST_F(FileSystemStatsInfoTest, AddDuplicateThrows) {
  add("src/a.cpp");
  FwdRef<FileEntity> dup = make_file("src/a.cpp");
  EXPECT_THROW(fsinfo.add_file(fs::path{"src/a.cpp"}, dup), std::runtime_error);

  // the original entry is untouched
  EXPECT_THAT(files("src"), ElementsAre("src/a.cpp"));
  EXPECT_EQ(dir("src").files.size(), 1u);
}

// ---------------------------------------------------------------------------
// lookup_file() / contains()
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, LookupFileByPathAndView) {
  FwdRef<FileEntity> a = add("src/a.cpp");
  FwdRef<FileEntity> b = add("b.cpp");

  auto la = fsinfo.lookup_file(fs::path{"src/a.cpp"});
  ASSERT_TRUE(la.has_value());
  EXPECT_EQ(*la, a);

  fs::path pb{"b.cpp"};
  auto lb = fsinfo.lookup_file(path_str_view{pb.native()});
  ASSERT_TRUE(lb.has_value());
  EXPECT_EQ(*lb, b);

  EXPECT_FALSE(fsinfo.lookup_file(fs::path{"src/missing.cpp"}).has_value());
  EXPECT_FALSE(fsinfo.lookup_file(fs::path{"a.cpp"}).has_value());
}

TEST_F(FileSystemStatsInfoTest, ContainsOnlyFiles) {
  add("src/a.cpp");
  EXPECT_TRUE(fsinfo.contains("src/a.cpp"));
  EXPECT_FALSE(fsinfo.contains("src"));
  EXPECT_FALSE(fsinfo.contains("a.cpp"));
}

TEST_F(FileSystemStatsInfoTest, LookupDirConstAndNonConst) {
  add("src/a.cpp");

  auto mut = fsinfo.lookup_dir(fs::path{"src"});
  ASSERT_TRUE(mut.has_value());
  mut->get().stats.covered_lines = 3;

  const FileSystemStatsInfo& cref = fsinfo;
  fs::path src{"src"};
  auto cst = cref.lookup_dir(path_str_view{src.native()});
  ASSERT_TRUE(cst.has_value());
  EXPECT_EQ(cst->get().stats.covered_lines, 3u);
  EXPECT_EQ(&cst->get(), &mut->get());

  EXPECT_FALSE(cref.lookup_dir(fs::path{"other"}).has_value());
  EXPECT_FALSE(fsinfo.lookup_dir(fs::path{"src/a.cpp"}).has_value());
}

// ---------------------------------------------------------------------------
// remove_file()
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, RemoveUnknownThrows) {
  EXPECT_THROW(fsinfo.remove_file("a.cpp"), std::runtime_error);
  add("src/a.cpp");
  EXPECT_THROW(fsinfo.remove_file("src/b.cpp"), std::runtime_error);
  EXPECT_THROW(fsinfo.remove_file("src"), std::runtime_error);
}

TEST_F(FileSystemStatsInfoTest, RemoveTwiceThrows) {
  add("src/a.cpp");
  fsinfo.remove_file("src/a.cpp");
  EXPECT_THROW(fsinfo.remove_file("src/a.cpp"), std::runtime_error);
}

TEST_F(FileSystemStatsInfoTest, RemoveLastNestedFilePrunesEmptyDirs) {
  add("src/core/a.cpp");
  fsinfo.remove_file("src/core/a.cpp");

  EXPECT_FALSE(fsinfo.contains("src/core/a.cpp"));
  EXPECT_FALSE(fsinfo.lookup_file(fs::path{"src/core/a.cpp"}).has_value());
  EXPECT_FALSE(has_dir("src/core"));
  EXPECT_FALSE(has_dir("src"));
  // the root is never pruned, but must not reference removed dirs
  ASSERT_TRUE(has_dir(DEF_ROOT_PATH));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), IsEmpty());
  EXPECT_THAT(files(DEF_ROOT_PATH), IsEmpty());
}

TEST_F(FileSystemStatsInfoTest, RemoveKeepsDirWithOtherFiles) {
  add("src/a.cpp");
  add("src/b.cpp");
  fsinfo.remove_file("src/a.cpp");

  ASSERT_TRUE(has_dir("src"));
  EXPECT_THAT(files("src"), ElementsAre("src/b.cpp"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre("src"));
}

TEST_F(FileSystemStatsInfoTest, RemoveKeepsDirWithSubdirs) {
  add("src/a.cpp");
  add("src/x/b.cpp");
  fsinfo.remove_file("src/a.cpp");

  ASSERT_TRUE(has_dir("src"));
  EXPECT_THAT(files("src"), IsEmpty());
  EXPECT_THAT(subdirs("src"), ElementsAre("src/x"));
  EXPECT_THAT(files("src/x"), ElementsAre("src/x/b.cpp"));
}

TEST_F(FileSystemStatsInfoTest, RemovePrunesOnlyUpToNonEmptyAncestor) {
  add("src/a.cpp");
  add("src/x/y/b.cpp");
  fsinfo.remove_file("src/x/y/b.cpp");

  EXPECT_FALSE(has_dir("src/x/y"));
  EXPECT_FALSE(has_dir("src/x"));
  ASSERT_TRUE(has_dir("src"));
  EXPECT_THAT(subdirs("src"), IsEmpty());
  EXPECT_THAT(files("src"), ElementsAre("src/a.cpp"));
  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre("src"));
}

TEST_F(FileSystemStatsInfoTest, RemoveNonNormalizedPath) {
  add("src/a.cpp");
  fsinfo.remove_file("src/./x/../a.cpp");
  EXPECT_FALSE(fsinfo.contains("src/a.cpp"));
  EXPECT_FALSE(has_dir("src"));
}

TEST_F(FileSystemStatsInfoTest, RemoveTopLevelFile) {
  add("a.cpp");
  add("b.cpp");
  fsinfo.remove_file("a.cpp");

  EXPECT_FALSE(fsinfo.contains("a.cpp"));
  ASSERT_TRUE(has_dir(DEF_ROOT_PATH));
  EXPECT_THAT(files(DEF_ROOT_PATH), ElementsAre("b.cpp"));
}

TEST_F(FileSystemStatsInfoTest, ReAddAfterRemove) {
  add("src/a.cpp");
  fsinfo.remove_file("src/a.cpp");
  FwdRef<FileEntity> fe = add("src/a.cpp");

  EXPECT_THAT(subdirs(DEF_ROOT_PATH), ElementsAre("src"));
  EXPECT_THAT(files("src"), ElementsAre("src/a.cpp"));
  EXPECT_EQ(*fsinfo.lookup_file(fs::path{"src/a.cpp"}), fe);
}

// ---------------------------------------------------------------------------
// clear()
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, ClearRemovesEverything) {
  add("main.cpp");
  add("src/x/a.cpp");
  fsinfo.clear();

  EXPECT_FALSE(fsinfo.contains("main.cpp"));
  EXPECT_FALSE(fsinfo.contains("src/x/a.cpp"));
  EXPECT_FALSE(has_dir(DEF_ROOT_PATH));
  EXPECT_FALSE(has_dir("src"));
  EXPECT_FALSE(has_dir("src/x"));

  // usable again after clear
  add("src/x/a.cpp");
  EXPECT_THAT(subdirs("src"), ElementsAre("src/x"));
}

// ---------------------------------------------------------------------------
// DFS traversal through DirStackController and stats aggregation
// ---------------------------------------------------------------------------

TEST_F(FileSystemStatsInfoTest, PreOrderVisitsEveryDirParentFirst) {
  add("main.cpp");
  add("src/x/a.cpp");
  add("src/y/b.cpp");
  add("include/c.hpp");

  ConstDirStackController controller{fsinfo};
  std::vector<std::string> order;
  for (const auto& [path, _]:
      dag_dfs_traverse<DfsTraversalType::PRE>(controller)) {
    order.push_back(path.string());
  }

  EXPECT_THAT(order, UnorderedElementsAre(
    DEF_ROOT_PATH.string(), "src", "src/x", "src/y", "include"));
  ASSERT_FALSE(order.empty());
  EXPECT_EQ(order.front(), DEF_ROOT_PATH.string());
  auto pos = [&](const std::string& s) {
    return std::find(order.begin(), order.end(), s) - order.begin();
  };
  EXPECT_LT(pos("src"), pos("src/x"));
  EXPECT_LT(pos("src"), pos("src/y"));
}

TEST_F(FileSystemStatsInfoTest, PostOrderAggregationOfLineStats) {
  // same aggregation performed by Driver::aggregate_stats()
  auto set_stats = [](FwdRef<FileEntity> fe, std::size_t inc, std::size_t cov) {
    fe->get_included_lines() = inc;
    for (std::size_t i = 0; i < cov; ++i) {
      fe->increment_covered_lines();
    }
  };
  set_stats(add("main.cpp"), 10, 5);
  set_stats(add("src/a.cpp"), 20, 10);
  set_stats(add("src/x/b.cpp"), 30, 3);
  set_stats(add("src/x/c.cpp"), 40, 4);
  set_stats(add("include/d.hpp"), 7, 7);

  DirStackController controller{fsinfo};
  std::vector<std::string> order;
  for (auto& [path, dirinfo]:
      dag_dfs_traverse<DfsTraversalType::POST>(controller)) {
    order.push_back(path.string());
    for (const FwdRef<FileEntity> fe: dirinfo.files) {
      dirinfo.stats += *fe;
    }
    for (const auto& sd: dirinfo.subdirs) {
      dirinfo.stats += fsinfo.lookup_dir(sd)->get().stats;
    }
  }

  // post order: root is visited last
  ASSERT_FALSE(order.empty());
  EXPECT_EQ(order.back(), DEF_ROOT_PATH.string());

  EXPECT_EQ(dir("src/x").stats.included_lines, 70u);
  EXPECT_EQ(dir("src/x").stats.covered_lines, 7u);
  EXPECT_EQ(dir("src").stats.included_lines, 90u);
  EXPECT_EQ(dir("src").stats.covered_lines, 17u);
  EXPECT_EQ(dir("include").stats.included_lines, 7u);
  EXPECT_EQ(dir("include").stats.covered_lines, 7u);
  EXPECT_EQ(dir(DEF_ROOT_PATH).stats.included_lines, 107u);
  EXPECT_EQ(dir(DEF_ROOT_PATH).stats.covered_lines, 29u);
}

} // namespace
