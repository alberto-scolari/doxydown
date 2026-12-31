#include <doxydown/Driver.hpp>

#include <doxydown/DriverConfigParser.hpp>
#include <doxydown/config/config.h>

#include <CLI/CLI.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <iostream>
#include <string_view>

enum class CliCommand {
  NONE,
  INIT,
  BUILD,
  WATCH,
  CLEAN,
  COVER
};

static constexpr std::initializer_list<std::string_view> DOXIDOWN_CONF_FILES{
  "doxydown.yaml",
  "doxydown.yml",
  "doxydown.json"
};

int main(int argc, char** argv) {
  /* command-line options are parsed first; the config file then only fills
   * the options that were not given on the command line */
  DriverConfigParser config_parser;
  /* handle command line */
  CliCommand command = CliCommand::NONE;
  {
    CLI::App app{"Modern documentation for modern C++.\n"};
    app.get_formatter()->column_width(30);
    app.add_option("--title",
        config_parser.title,
        "Main page title.");
    app.add_option("--description",
        config_parser.description,
        "Main page description.");
    app.add_option("--output", config_parser.output,
        "Output directory.");
    app.add_option("--coverage", config_parser.coverage,
        "Code coverage file (.gcov or .json).");
    app.add_option("--style", config_parser.style_str,
        "Specify the style of documentation: plain or mkdocs.");
    app.set_version_flag("--version,-v", PACKAGE_VERSION, "Doxydown version.");
    app.fallthrough(true);
    app.add_subcommand("init",
        "Initialize configuration files.")->
        callback([&]() { command = CliCommand::INIT; });
    app.add_subcommand("build",
        "Build documentation in output directory.")->
        callback([&]() { command = CliCommand::BUILD; });
    app.add_subcommand("watch",
        "Watch the documentation's source files and rebuild it on changes.")->
        callback([&]() { command = CliCommand::WATCH; });
    app.add_subcommand("clean",
        "Clean output directory.")->
        callback([&]() { command = CliCommand::CLEAN; });
    app.add_subcommand("cover",
        "Output code coverage data to stdout in JSON format.")->
        callback([&]() { command = CliCommand::COVER; });
    app.require_subcommand(1);
    CLI11_PARSE(app, argc, argv);
  }
  config_parser.canonicalize_cli_paths();

  auto iter = std::ranges::find_if(DOXIDOWN_CONF_FILES, [](const std::string_view& f) {
    return std::filesystem::exists(f);
  });
  std::string_view config_opt{iter != DOXIDOWN_CONF_FILES.end() ?
    std::string_view{*iter} : std::string_view{}};

  if (config_opt.size() > 0) {
    config_parser.parse_config_yaml(config_opt);
  }

  Driver driver(config_parser);

  switch (command) {
    case CliCommand::NONE: {
      std::cerr << "No command specified" << std::endl;
      std::exit(1);
      break;
    }
    case CliCommand::INIT: {
      driver.init();
      break;
    }
    case CliCommand::BUILD: {
      driver.build();
      break;
    }
    case CliCommand::WATCH: {
      driver.watch();
      break;
    }
    case CliCommand::CLEAN: {
      driver.clean();
      break;
    }
    case CliCommand::COVER: {
      driver.cover();
      break;
    }
  }
  return 0;
}
