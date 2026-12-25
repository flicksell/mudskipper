// A project's own toolchain file chained from mud's (toolchain.md, "A chained toolchain file"):
// what it sets wins, except the compilers and the search restrictions.
#include "doctest/doctest.h"

#include <filesystem>
#include <string>

#include "../util/test_support.hpp"
#include "toolchain/toolchain.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

mud::Profile profile() {
  mud::Profile profile;
  profile.os = mud::Os::linux_os;
  profile.compiler.cc = "/usr/bin/mud-cc";
  profile.compiler.cxx = "/usr/bin/mud-c++";
  profile.compiler.id = "GNU";
  profile.build_type = "Debug";
  return profile;
}

struct Ran {
  int exit_code = 0;
  std::string output;
};

// Includes mud's toolchain file chaining `chained_text` in script mode, then prints `PRINT`.
Ran include_chained(const fs::path& dir, const std::string& chained_text) {
  const fs::path chained = dir / "project-toolchain.cmake";
  test::put(chained, chained_text);
  const fs::path mine = dir / "mud.cmake";
  test::put(mine, mud::toolchain_file(profile(), false, chained, "mud-error.txt"));
  test::put(dir / "script.cmake",
            "include(\"" + mine.generic_string() + "\")\n"
            "message(\"FROM_CHAINED=${FROM_CHAINED}\")\n"
            "message(\"CXX=${CMAKE_CXX_COMPILER}\")\n"
            "message(\"USE_PACKAGE_REGISTRY=${CMAKE_FIND_USE_PACKAGE_REGISTRY}\")\n");
  mud::Command command;
  command.program = MUD_TEST_CMAKE;
  command.cwd = dir;
  command.args = {"-P", (dir / "script.cmake").string()};
  const auto captured = mud::capture(command);
  REQUIRE(captured.has_value());
  return {captured->exit_code, captured->out + captured->err};
}

bool has(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("chained toolchain: its settings win, mud's compilers and restrictions stay") {
  const test::TempDir temp;
  const Ran ran = include_chained(temp.path, "set(FROM_CHAINED yes)\n"
                                             "set(CMAKE_FIND_USE_PACKAGE_REGISTRY ON)\n");
  INFO(ran.output);
  CHECK(ran.exit_code == 0);
  CHECK(has(ran.output, "FROM_CHAINED=yes"));
  CHECK(has(ran.output, "CXX=/usr/bin/mud-c++"));
  CHECK(has(ran.output, "USE_PACKAGE_REGISTRY=OFF"));
}

TEST_CASE("chained toolchain: one that sets another compiler stops the configure") {
  const test::TempDir temp;
  const Ran ran = include_chained(temp.path, "set(CMAKE_CXX_COMPILER /opt/other/g++)\n");
  INFO(ran.output);
  CHECK(ran.exit_code != 0);
  const std::string error = test::get(temp.path / "mud-error.txt");
  CHECK(has(error, "sets the compiler to `/opt/other/g++`, and mud builds with `/usr/bin/mud-c++`"));
  CHECK(has(error, "the toolchain file `"));
  CHECK(has(error, "\nremove the line that sets the compiler"));
}

TEST_CASE("chained toolchain: the file is included before mud's search restrictions") {
  const std::string text =
      mud::toolchain_file(profile(), false, "/p/tc.cmake", "mud-error.txt");
  const auto include = text.find("include(\"/p/tc.cmake\")");
  const auto restriction = text.find("CMAKE_FIND_USE_PACKAGE_REGISTRY");
  REQUIRE(include != std::string::npos);
  REQUIRE(restriction != std::string::npos);
  CHECK(include < restriction);
  // Without one, nothing of it is there.
  CHECK_FALSE(has(mud::toolchain_file(profile()), "include("));
}

TEST_CASE("chained toolchain: builds the file starts do not get mud's toolchain file") {
  // vcpkg installs from its toolchain file, and CMake 4.5 checks the compiler of a build with the
  // toolchain file of the environment, whatever the command line names.
  const test::TempDir temp;
  test::put(temp.path / "chained.cmake",
            "message(\"INSIDE=[$ENV{CMAKE_TOOLCHAIN_FILE}][$ENV{CMAKE_GENERATOR}]\")\n");
  test::put(temp.path / "mud.cmake", mud::toolchain_file(profile(), false,
                                                         temp.path / "chained.cmake", "e.txt"));
  test::put(temp.path / "script.cmake",
            "set(ENV{CMAKE_TOOLCHAIN_FILE} /p/mud.cmake)\n"
            "set(ENV{CMAKE_GENERATOR} Ninja)\n"
            "include(\"" + (temp.path / "mud.cmake").generic_string() + "\")\n"
            "message(\"AFTER=[$ENV{CMAKE_TOOLCHAIN_FILE}][$ENV{CMAKE_GENERATOR}]\")\n");
  mud::Command command;
  command.program = MUD_TEST_CMAKE;
  command.args = {"-P", (temp.path / "script.cmake").string()};
  const auto ran = mud::capture(command);
  REQUIRE(ran.has_value());
  const std::string output = ran->out + ran->err;
  INFO(output);
  CHECK(ran->exit_code == 0);
  CHECK(has(output, "INSIDE=[][]"));
  CHECK(has(output, "AFTER=[/p/mud.cmake][Ninja]"));
}

TEST_CASE("chained toolchain: mud's compiler by its bare name is mud's compiler") {
  const test::TempDir temp;
  const Ran ran = include_chained(temp.path, "set(CMAKE_C_COMPILER MUD-CC.exe)\n"
                                             "set(CMAKE_CXX_COMPILER mud-c++)\n");
  INFO(ran.output);
  CHECK(ran.exit_code == 0);
  CHECK(has(ran.output, "CXX=/usr/bin/mud-c++"));
}
