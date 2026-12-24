// Helpers for the hook tests: stand-in store packages written into a temporary folder, and one
// configure of a case under tests/unit/intercept/cases/ with the hook.
#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "../util/test_support.hpp"
#include "doctest/doctest.h"
#include "intercept/intercept.hpp"
#include "util/process.hpp"

namespace itest {

namespace fs = std::filesystem;

inline std::string lower(std::string text) {
  std::ranges::transform(text, text.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

// A config package `name` with `version` under `prefix`, as <lower>-config.cmake so that any
// spelling of the name finds it. `body` is the config file; returns its folder.
inline fs::path config_package(const fs::path& prefix, const std::string& name,
                               const std::string& version, const std::string& body) {
  const fs::path dir = prefix / "lib" / "cmake" / name;
  test::put(dir / (lower(name) + "-config.cmake"), body);
  test::put(dir / (lower(name) + "-config-version.cmake"),
            "set(PACKAGE_VERSION \"" + version + "\")\n"
            "if(PACKAGE_FIND_VERSION VERSION_GREATER PACKAGE_VERSION)\n"
            "  set(PACKAGE_VERSION_COMPATIBLE FALSE)\n"
            "else()\n"
            "  set(PACKAGE_VERSION_COMPATIBLE TRUE)\n"
            "endif()\n");
  return dir;
}

// The config text that defines one interface target, guarded like an exported targets file.
inline std::string defines(const std::string& target, const std::string& extra = "") {
  return extra + "if(NOT TARGET " + target + ")\n  add_library(" + target +
         " INTERFACE IMPORTED)\nendif()\n";
}

// A known package with one CMake name.
inline mud::KnownPackage known(const std::string& package, const fs::path& prefix,
                               const std::string& find, const fs::path& config_dir = {}) {
  mud::KnownPackage known;
  known.name = package;
  known.prefix = prefix;
  known.source_dir = prefix.parent_path() / "src" / package;
  known.names.push_back(mud::KnownName{find, config_dir, false});
  return known;
}

struct Run {
  int exit_code = -1;
  std::string output;
  std::vector<mud::Request> requests;
  fs::path build;
};

inline fs::path case_dir(const std::string& name) {
  return fs::path(MUD_TEST_DATA_DIR) / "unit" / "intercept" / "cases" / name;
}

// Configures the project in `source` with the hook told `state`, in folders under `temp`. The
// project gets -DDECOY=<temp>/decoy for packages it should never see.
inline Run configure_source(const fs::path& temp, const fs::path& source,
                            const mud::HookState& state,
                            const std::vector<std::string>& extra = {}) {
  Run run;
  const auto hook = mud::install_hook(temp / "home");
  REQUIRE(hook.has_value());
  const fs::path hook_dir = temp / "hook";
  REQUIRE(mud::write_hook_state(hook_dir, state).has_value());
  std::vector<fs::path> prefixes;
  for (const mud::KnownPackage& package : state.known) {
    prefixes.push_back(package.prefix);
  }
  run.build = temp / "build";

  mud::Command command;
  command.program = MUD_TEST_CMAKE;
  command.args = {"-S", source.string(), "-B", run.build.string(), "-G", "Ninja",
                  std::string("-DCMAKE_MAKE_PROGRAM=") + MUD_TEST_NINJA,
                  "-DDECOY=" + (temp / "decoy").generic_string(), "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"};
  command.env = mud::offline_environment(temp / "home");
  if (state.open) { // as the driver does: the store's folders in the environment
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    for (const fs::path& prefix : std::exchange(prefixes, {})) {
      command.env["CMAKE_PREFIX_PATH"] += prefix.string() + separator;
    }
  }
  for (const std::string& arg : mud::hook_arguments(*hook, hook_dir, prefixes)) {
    command.args.push_back(arg);
  }
  command.args.insert(command.args.end(), extra.begin(), extra.end());

  const auto captured = mud::capture(command);
  REQUIRE(captured.has_value());
  run.exit_code = captured->exit_code;
  run.output = captured->out + captured->err;
  auto requests = mud::read_requests(hook_dir);
  REQUIRE(requests.has_value());
  run.requests = std::move(*requests);
  return run;
}

// Configures case `name` under tests/unit/intercept/cases/, as configure_source does.
inline Run configure(const fs::path& temp, const std::string& name, const mud::HookState& state,
                     const std::vector<std::string>& extra = {}) {
  return configure_source(temp, case_dir(name), state, extra);
}

inline bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// The "-- R <text>" lines of a configure's output, in order.
inline std::vector<std::string> results(const std::string& output) {
  std::vector<std::string> lines;
  std::istringstream in(output);
  for (std::string line; std::getline(in, line);) {
    if (line.ends_with('\r')) line.pop_back();
    if (line.starts_with("-- R ")) lines.push_back(line.substr(5));
  }
  return lines;
}

// The same of a configure of case `name` by CMake alone, without mud.
inline std::vector<std::string> plain_results(const fs::path& temp, const std::string& name,
                                              const std::vector<std::string>& extra = {}) {
  mud::Command command;
  command.program = MUD_TEST_CMAKE;
  command.args = {"-S", case_dir(name).string(), "-B", (temp / "plain").string(), "-G", "Ninja",
                  std::string("-DCMAKE_MAKE_PROGRAM=") + MUD_TEST_NINJA};
  command.args.insert(command.args.end(), extra.begin(), extra.end());
  const auto captured = mud::capture(command);
  REQUIRE(captured.has_value());
  const std::string output = captured->out + captured->err;
  INFO(output);
  REQUIRE(captured->exit_code == 0);
  return results(captured->out);
}

// The output line "-- R <text>" is there.
inline bool printed(const Run& run, const std::string& text) {
  return contains(run.output, "-- R " + text + "\n");
}

} // namespace itest
