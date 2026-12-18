#include "doctest/doctest.h"

#include <filesystem>

#include "util/process.hpp"

// docs/contracts/testing.md, "Unit tests that run CMake".
TEST_CASE("the unit tests are given the cmake and ninja of the bootstrap build") {
  for (const char* tool : {MUD_TEST_CMAKE, MUD_TEST_NINJA}) {
    CAPTURE(tool);
    CHECK(std::filesystem::path(tool).is_absolute());
    mud::Command command;
    command.program = tool;
    command.args = {"--version"};
    const mud::Result<mud::Captured> ran = mud::capture(command);
    REQUIRE(ran.has_value());
    CHECK(ran->exit_code == 0);
    CHECK_FALSE(ran->out.empty());
  }
}
