/**
 * Unit tests for Driver::apply_changes(), the step watch() runs whenever source
 * files are added, changed or deleted.
 *
 * Each test builds a small project in a temporary directory (which becomes the
 * working directory): two headers with one countable line each per function,
 * a JSON coverage file and a doxydown.yaml. After the initial build(), files
 * must stay tracked in the file system info across any number of changes, and
 * coverage must be recomputed from scratch on every change, not accumulated.
 */
#include <doxydown/Driver.hpp>

#include <doxydown/DriverConfigParser.hpp>
#include <doxydown/FileSystemStatsInfo.hpp>
#include <doxydown/FileUtils.hpp>
#include <doxydown/entities/FileEntity.hpp>
#include <doxydown/entities/LineStats.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>

namespace fs = std::filesystem;

namespace {

// the `return` lines (2 and 5, 1-based) are the countable ones
constexpr std::string_view kA =
  "int fa() {\n"
  "  return 1;\n"
  "}\n"
  "int fa2() {\n"
  "  return 2;\n"
  "}\n";

// the `return` line (2, 1-based) is the countable one
constexpr std::string_view kB =
  "int fb() {\n"
  "  return 1;\n"
  "}\n";

// a.hpp: line 2 run 3 times, line 5 never; b.hpp: line 2 run 7 times
constexpr std::string_view kCoverage = R"({
  "files": [
    {"file": "src/a.hpp", "lines": [
      {"line_number": 2, "count": 3},
      {"line_number": 5, "count": 0}
    ]},
    {"file": "src/b.hpp", "lines": [
      {"line_number": 2, "count": 7}
    ]}
  ]
})";

constexpr std::string_view kConfig =
  "files:\n"
  "  - \"src/*.hpp\"\n"
  "output: out\n"
  "coverage: coverage.json\n";

using file_set = std::unordered_set<fs::path>;

class DriverChangesTest: public ::testing::Test {
protected:
  fs::path old_cwd;
  fs::path dir;
  DriverConfigParser config;
  std::unique_ptr<Driver> driver;

  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    dir = fs::temp_directory_path() / "doxydown_tests" /
      (std::string{info->test_suite_name()} + "_" + info->name());
    fs::remove_all(dir);
    fs::create_directories(dir / "src");
    old_cwd = fs::current_path();
    fs::current_path(dir);

    write("src/a.hpp", kA);
    write("src/b.hpp", kB);
    write("coverage.json", kCoverage);
    write("doxydown.yaml", kConfig);

    config.parse_config_yaml("doxydown.yaml");
    driver = std::make_unique<Driver>(config);
    driver->build();
  }

  void TearDown() override {
    driver.reset();
    fs::current_path(old_cwd);
    std::error_code ec;
    fs::remove_all(dir, ec);
  }

  static void write(const fs::path& p, std::string_view content) {
    std::ofstream{p} << content;
  }

  const FileSystemStatsInfo& fsinfo() const { return driver->get_fsinfo(); }

  LineStats dir_stats(const fs::path& p) const {
    auto d = fsinfo().lookup_dir(p);
    if (not d) {
      throw std::runtime_error("directory not tracked: " + p.string());
    }
    return d->get().stats;
  }

  const FileEntity& file(const fs::path& p) {
    // lookup_file() is not const
    auto f = const_cast<FileSystemStatsInfo&>(fsinfo()).lookup_file(p);
    if (not f) {
      throw std::runtime_error("file not tracked: " + p.string());
    }
    return **f;
  }

  int line_count(const fs::path& p, std::size_t line_number) {
    return file(p).get_line_counts().at(line_number - 1);
  }

  void expect_initial_coverage() {
    EXPECT_EQ(dir_stats(DEF_ROOT_PATH).included_lines, 3u);
    EXPECT_EQ(dir_stats(DEF_ROOT_PATH).covered_lines, 2u);
    EXPECT_EQ(dir_stats("src").included_lines, 3u);
    EXPECT_EQ(dir_stats("src").covered_lines, 2u);
    EXPECT_EQ(file("src/a.hpp").get_covered_lines(), 1u);
    EXPECT_EQ(file("src/b.hpp").get_covered_lines(), 1u);
    EXPECT_EQ(line_count("src/a.hpp", 2), 3);
    EXPECT_EQ(line_count("src/a.hpp", 5), 0);
    EXPECT_EQ(line_count("src/b.hpp", 2), 7);
  }
};

TEST_F(DriverChangesTest, BuildTracksFilesAndCountsCoverage) {
  EXPECT_TRUE(fsinfo().contains("src/a.hpp"));
  EXPECT_TRUE(fsinfo().contains("src/b.hpp"));
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, ChangedFileStaysTracked) {
  driver->apply_changes({}, {"src/a.hpp"}, {});
  EXPECT_TRUE(fsinfo().contains("src/a.hpp"));
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, SameFileCanChangeRepeatedly) {
  // the second change used to throw from FileSystemStatsInfo::remove_file()
  for (int i = 0; i < 3; ++i) {
    ASSERT_NO_THROW(driver->apply_changes({}, {"src/a.hpp"}, {})) << "change " << i;
    EXPECT_TRUE(fsinfo().contains("src/a.hpp"));
  }
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, RecountingDoesNotAccumulate) {
  // b.hpp never changes: its counts and the directory totals must not grow
  driver->apply_changes({}, {"src/a.hpp"}, {});
  driver->apply_changes({}, {"src/a.hpp"}, {});
  driver->apply_changes({}, {}, {});
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, ChangedContentIsParsedAgain) {
  write("src/a.hpp", std::string{kA} + "int fa3() {\n  return 3;\n}\n");
  driver->apply_changes({}, {"src/a.hpp"}, {});
  EXPECT_EQ(file("src/a.hpp").get_included_lines(), 3u);
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).included_lines, 4u);
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).covered_lines, 2u);
}

TEST_F(DriverChangesTest, AddedFileIsTracked) {
  write("src/c.hpp", "int fc() {\n  return 1;\n}\n");
  driver->apply_changes({"src/c.hpp"}, {}, {});
  EXPECT_TRUE(fsinfo().contains("src/c.hpp"));
  // no coverage data for c.hpp: one more included line, none covered
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).included_lines, 4u);
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).covered_lines, 2u);

  // and it can then change and be deleted like the others
  ASSERT_NO_THROW(driver->apply_changes({}, {"src/c.hpp"}, {}));
  fs::remove("src/c.hpp");
  ASSERT_NO_THROW(driver->apply_changes({}, {}, {"src/c.hpp"}));
  EXPECT_FALSE(fsinfo().contains("src/c.hpp"));
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, FileWithoutEntitiesCanChange) {
  // such a file has no entry in the registry catalog
  write("src/empty.hpp", "// nothing to document\n");
  driver->apply_changes({"src/empty.hpp"}, {}, {});
  ASSERT_NO_THROW(driver->apply_changes({}, {"src/empty.hpp"}, {}));
  ASSERT_NO_THROW(driver->apply_changes({}, {"src/empty.hpp"}, {}));
  EXPECT_TRUE(fsinfo().contains("src/empty.hpp"));
  fs::remove("src/empty.hpp");
  ASSERT_NO_THROW(driver->apply_changes({}, {}, {"src/empty.hpp"}));
  EXPECT_FALSE(fsinfo().contains("src/empty.hpp"));
  expect_initial_coverage();
}

TEST_F(DriverChangesTest, DeletedFileIsRemoved) {
  fs::remove("src/b.hpp");
  driver->apply_changes({}, {}, {"src/b.hpp"});
  EXPECT_FALSE(fsinfo().contains("src/b.hpp"));
  EXPECT_TRUE(fsinfo().contains("src/a.hpp"));
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).included_lines, 2u);
  EXPECT_EQ(dir_stats(DEF_ROOT_PATH).covered_lines, 1u);
}

TEST_F(DriverChangesTest, AbsolutePathsAreAccepted) {
  // the watcher reports absolute paths for absolute patterns
  const fs::path abs = fs::current_path() / "src" / "a.hpp";
  ASSERT_NO_THROW(driver->apply_changes({}, {abs}, {}));
  ASSERT_NO_THROW(driver->apply_changes({}, {abs}, {}));
  EXPECT_TRUE(fsinfo().contains("src/a.hpp"));
  expect_initial_coverage();
}

} // namespace
