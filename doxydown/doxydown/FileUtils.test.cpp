/**
 * Unit tests for to_cwd_relative(), which turns source paths into normalized
 * paths relative to the current working directory, without resolving symbolic
 * links.
 */
#include <doxydown/FileUtils.hpp>

#include <gtest/gtest.h>

#include <filesystem>

namespace fs = std::filesystem;

namespace {

TEST(ToCwdRelativeTest, RelativePathIsOnlyNormalized) {
  EXPECT_EQ(to_cwd_relative("src/a.cpp"), fs::path{"src/a.cpp"});
  EXPECT_EQ(to_cwd_relative("./src/./x/../a.cpp"), fs::path{"src/a.cpp"});
  EXPECT_EQ(to_cwd_relative("../other/a.cpp"), fs::path{"../other/a.cpp"});
}

TEST(ToCwdRelativeTest, AbsolutePathUnderCwdBecomesRelative) {
  const fs::path cwd = fs::current_path();
  EXPECT_EQ(to_cwd_relative(cwd / "src" / "a.cpp"), fs::path{"src/a.cpp"});
  EXPECT_EQ(to_cwd_relative(cwd / "src" / "x" / ".." / "a.cpp"), fs::path{"src/a.cpp"});
}

TEST(ToCwdRelativeTest, AbsolutePathOutsideCwdClimbsUp) {
  const fs::path cwd = fs::current_path();
  ASSERT_TRUE(cwd.has_parent_path());
  const fs::path sibling = cwd.parent_path() / "sibling" / "a.cpp";
  EXPECT_EQ(to_cwd_relative(sibling), fs::path{"../sibling/a.cpp"});
}

TEST(ToCwdRelativeTest, ResultNeverHasRootForPathsOnSameRoot) {
  const fs::path cwd = fs::current_path();
  const fs::path at_root = cwd.root_path() / "a.cpp";
  const fs::path res = to_cwd_relative(at_root);
  EXPECT_FALSE(res.has_root_path()) << res;
  // resolves to the same file
  EXPECT_EQ((cwd / res).lexically_normal(), at_root);
}

TEST(ToCwdRelativeTest, SymlinksAreNotResolved) {
  // lexical conversion: a path through a symlink keeps its components
  const fs::path tmp = fs::temp_directory_path() / "doxydown_tests" / "ToCwdRelativeSymlink";
  fs::remove_all(tmp);
  fs::create_directories(tmp / "real");
  std::error_code ec;
  fs::create_directory_symlink(tmp / "real", tmp / "link", ec);
  if (ec) {
    GTEST_SKIP() << "cannot create symlinks here: " << ec.message();
  }
  const fs::path cwd = fs::current_path();
  fs::current_path(tmp);
  const fs::path res = to_cwd_relative(fs::current_path() / "link" / "a.cpp");
  fs::current_path(cwd);
  fs::remove_all(tmp);
  EXPECT_EQ(res, fs::path{"link/a.cpp"});
}

} // namespace
