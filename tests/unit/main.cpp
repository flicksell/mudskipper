#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <filesystem>

#include "cli/cli.hpp"
#include "intercept/intercept.hpp"

// On macOS the configures that tests run get this program as their pkg-config, as the mud
// program would be (intercept.hpp, hook_environment): it acts as pkg-config under that name.
int main(int argc, char** argv) {
  if (argc > 0 && std::filesystem::path(argv[0]).stem() == mud::pkg_config_program_name) {
    return mud::run_cli(argc, argv);
  }
  return doctest::Context(argc, argv).run();
}
