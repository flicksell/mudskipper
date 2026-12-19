#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "cli/cli.hpp"
#include "intercept/intercept.hpp"
#include "util/test_support.hpp"

int main(int argc, char** argv) {
#ifdef _WIN32
  // A child process of a test (test_support.hpp, "Child processes on Windows").
  if (argc >= 3 && std::string_view(argv[1]) == "--child") {
    return test::run_child(argv[2], std::vector<std::string>(argv + 3, argv + argc));
  }
  if (const auto code = test::run_stand_in(argc, argv)) {
    return *code;
  }
#endif
  // On macOS the configures that tests run get this program as their pkg-config, as the mud
  // program would be (intercept.hpp, hook_environment): it acts as pkg-config under that name.
  if (argc > 0 && std::filesystem::path(argv[0]).stem() == mud::pkg_config_program_name) {
    return mud::run_cli(argc, argv);
  }
  // The index is the one inside this program, whatever the user's MUD_HOME holds; a test that
  // fetches one says where from.
  const test::ScopedEnv builtin_index("MUD_INDEX", std::string("builtin"));
  return doctest::Context(argc, argv).run();
}
