#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include <string>
#include <string_view>
#include <vector>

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
  return doctest::Context(argc, argv).run();
}
