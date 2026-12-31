/**
 * Unit tests for DriverConfigParser, focusing on how command-line options and
 * the configuration file are combined.
 *
 * In main(), CLI11 first stores the command-line options directly into the
 * public members (title, description, output, coverage, style_str); then
 * parse_config_yaml() reads the configuration file. Options given on the
 * command line must take precedence over the ones in the file, which only fill
 * the options left unset. Paths from the command line are then made weakly
 * canonical by canonicalize_cli_paths(), like the paths from the file.
 */
#include <doxydown/DriverConfigParser.hpp>

#include <doxydown/FileUtils.hpp>
#include <doxydown/StyleOption.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fs = std::filesystem;

namespace {

class DriverConfigParserTest: public ::testing::Test {
protected:
  fs::path dir;
  DriverConfigParser parser;

  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    dir = fs::temp_directory_path() / "doxydown_tests" /
      (std::string{info->test_suite_name()} + "_" + info->name());
    fs::remove_all(dir);
    fs::create_directories(dir);
  }

  void TearDown() override {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }

  // writes `content` into a config file and parses it
  void parse_config(std::string_view content) {
    const fs::path file = dir / "doxydown.yaml";
    std::ofstream{file} << content;
    parser.parse_config_yaml(file.string());
  }

  // a full config file, with paths inside the test directory
  std::string full_config() const {
    return std::format(
      "title: File Title\n"
      "description: File description.\n"
      "style: plain\n"
      "output: {}\n"
      "coverage: {}\n",
      (dir / "file_out").string(), (dir / "file_cov.json").string());
  }

  // as main() does once CLI11 has filled the members
  void after_cli() {
    parser.canonicalize_cli_paths();
  }

  // how paths are stored, both from the command line and from the file
  static fs::path canonical(const fs::path& p) {
    return fs::weakly_canonical(p);
  }
};

// ---------------------------------------------------------------------------
// defaults and single sources
// ---------------------------------------------------------------------------

TEST_F(DriverConfigParserTest, Defaults) {
  EXPECT_EQ(parser.get_title(), "");
  EXPECT_EQ(parser.get_description(), "");
  EXPECT_EQ(parser.get_output(), DEF_ROOT_PATH);
  EXPECT_FALSE(parser.get_coverage().has_value());
  EXPECT_EQ(parser.get_style(), StyleOption::MKDOCS);
  EXPECT_FALSE(parser.get_config_file().has_value());
}

TEST_F(DriverConfigParserTest, ConfigFileOnly) {
  parse_config(full_config());
  EXPECT_EQ(parser.get_title(), "File Title");
  EXPECT_EQ(parser.get_description(), "File description.");
  EXPECT_EQ(parser.get_style(), StyleOption::PLAIN);
  EXPECT_EQ(parser.get_output(), canonical(dir / "file_out"));
  ASSERT_TRUE(parser.get_coverage().has_value());
  EXPECT_EQ(*parser.get_coverage(), canonical(dir / "file_cov.json"));
  ASSERT_TRUE(parser.get_config_file().has_value());
  EXPECT_EQ(*parser.get_config_file(), dir / "doxydown.yaml");
}

TEST_F(DriverConfigParserTest, CommandLineOnly) {
  parser.title = "Cli Title";
  parser.description = "Cli description.";
  parser.output = dir / "cli_out";
  parser.coverage = dir / "cli_cov.json";
  parser.style_str = "plain";
  after_cli();
  EXPECT_EQ(parser.get_title(), "Cli Title");
  EXPECT_EQ(parser.get_description(), "Cli description.");
  EXPECT_EQ(parser.get_output(), canonical(dir / "cli_out"));
  EXPECT_EQ(parser.get_coverage(), canonical(dir / "cli_cov.json"));
  EXPECT_EQ(parser.get_style(), StyleOption::PLAIN);
}

// ---------------------------------------------------------------------------
// command line overrides the config file
// ---------------------------------------------------------------------------

TEST_F(DriverConfigParserTest, CommandLineOverridesOutput) {
  parser.output = dir / "cli_out";
  after_cli();
  parse_config(full_config());
  EXPECT_EQ(parser.get_output(), canonical(dir / "cli_out"));
  // the other values still come from the file
  EXPECT_EQ(parser.get_title(), "File Title");
  EXPECT_EQ(parser.get_coverage(), canonical(dir / "file_cov.json"));
}

TEST_F(DriverConfigParserTest, CommandLineOverridesCoverage) {
  parser.coverage = dir / "cli_cov.json";
  after_cli();
  parse_config(full_config());
  EXPECT_EQ(parser.get_coverage(), canonical(dir / "cli_cov.json"));
  EXPECT_EQ(parser.get_output(), canonical(dir / "file_out"));
}

TEST_F(DriverConfigParserTest, CommandLineOverridesTitleAndDescription) {
  parser.title = "Cli Title";
  parser.description = "Cli description.";
  parse_config(full_config());
  EXPECT_EQ(parser.get_title(), "Cli Title");
  EXPECT_EQ(parser.get_description(), "Cli description.");
}

TEST_F(DriverConfigParserTest, CommandLineOverridesStyle) {
  parser.style_str = "mkdocs";
  parse_config(full_config()); // style: plain
  EXPECT_EQ(parser.get_style(), StyleOption::MKDOCS);
}

TEST_F(DriverConfigParserTest, CommandLineOverridesEverything) {
  parser.title = "Cli Title";
  parser.description = "Cli description.";
  parser.output = dir / "cli_out";
  parser.coverage = dir / "cli_cov.json";
  parser.style_str = "mkdocs";
  after_cli();
  parse_config(full_config());
  EXPECT_EQ(parser.get_title(), "Cli Title");
  EXPECT_EQ(parser.get_description(), "Cli description.");
  EXPECT_EQ(parser.get_output(), canonical(dir / "cli_out"));
  EXPECT_EQ(parser.get_coverage(), canonical(dir / "cli_cov.json"));
  EXPECT_EQ(parser.get_style(), StyleOption::MKDOCS);
}

TEST_F(DriverConfigParserTest, ConfigFillsOnlyUnsetValues) {
  parser.title = "Cli Title";
  parse_config("description: File description.\n");
  EXPECT_EQ(parser.get_title(), "Cli Title");
  EXPECT_EQ(parser.get_description(), "File description.");
  EXPECT_EQ(parser.get_output(), DEF_ROOT_PATH);
  EXPECT_EQ(parser.get_style(), StyleOption::MKDOCS);
}

// ---------------------------------------------------------------------------
// canonicalization of command-line paths
// ---------------------------------------------------------------------------

TEST_F(DriverConfigParserTest, CommandLinePathsAreCanonical) {
  parser.output = dir / "a" / ".." / "out";
  parser.coverage = dir / "." / "cov.json";
  after_cli();
  EXPECT_EQ(parser.get_output(), canonical(dir / "out"));
  EXPECT_EQ(parser.get_coverage(), canonical(dir / "cov.json"));
  EXPECT_TRUE(parser.get_output().is_absolute());
}

TEST_F(DriverConfigParserTest, RelativeCommandLinePathsAreResolvedFromCwd) {
  parser.output = fs::path{"rel"} / "out";
  after_cli();
  EXPECT_EQ(parser.get_output(), canonical(fs::current_path() / "rel" / "out"));
}

TEST_F(DriverConfigParserTest, CommandLineAndFileGiveSamePath) {
  // the same path, given on the command line or in the file, is stored equally
  parser.output = dir / "x" / ".." / "same";
  after_cli();
  DriverConfigParser from_file;
  const fs::path file = dir / "doxydown.yaml";
  std::ofstream{file} << std::format("output: {}\n", (dir / "x" / ".." / "same").string());
  from_file.parse_config_yaml(file.string());
  EXPECT_EQ(parser.get_output(), from_file.get_output());
}

TEST_F(DriverConfigParserTest, UnsetCommandLinePathsStayUnset) {
  after_cli();
  EXPECT_EQ(parser.get_output(), DEF_ROOT_PATH);
  EXPECT_FALSE(parser.get_coverage().has_value());
}

TEST_F(DriverConfigParserTest, CanonicalizationIsIdempotent) {
  parser.output = dir / "a" / ".." / "out";
  after_cli();
  const fs::path once = parser.get_output();
  after_cli();
  EXPECT_EQ(parser.get_output(), once);
}

// ---------------------------------------------------------------------------
// style errors
// ---------------------------------------------------------------------------

TEST_F(DriverConfigParserTest, InvalidCommandLineStyleThrows) {
  parser.style_str = "fancy";
  EXPECT_THROW(parser.get_style(), std::runtime_error);
}

TEST_F(DriverConfigParserTest, InvalidConfigStyleThrows) {
  EXPECT_THROW(parse_config("style: fancy\n"), std::runtime_error);
}

TEST_F(DriverConfigParserTest, CommandLineStyleSkipsConfigStyle) {
  // an invalid style in the file is not even read when given on the CLI
  parser.style_str = "plain";
  EXPECT_NO_THROW(parse_config("style: fancy\n"));
  EXPECT_EQ(parser.get_style(), StyleOption::PLAIN);
}

} // namespace
