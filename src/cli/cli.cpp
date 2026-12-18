// Skeleton: only --version is implemented. The cli workstream replaces this file.
#include "cli/cli.hpp"

#include <cstdio>
#include <string>
#include <string_view>

#include "util/names.hpp"
#include "util/result.hpp"

namespace mud {

int run_cli(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--version") {
    std::printf("%s %s\n", std::string(names::tool).c_str(), MUD_VERSION);
    return 0;
  }
  std::fprintf(stderr, "error: not implemented yet\n");
  return exit_usage;
}

} // namespace mud
