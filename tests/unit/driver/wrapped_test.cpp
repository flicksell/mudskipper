// Wrapped mode's readers: the scan of a top-level CMakeLists.txt, and CMake's File API reply and
// CTest's list of tests, against files captured from real runs (data/fileapi).
#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/wrapped.hpp"

namespace fs = std::filesystem;
using namespace mud::wrapped;

namespace {

const fs::path data = fs::path(MUD_TEST_DATA_DIR) / "unit" / "driver" / "data" / "fileapi";

using Strings = std::vector<std::string>;

} // namespace

TEST_CASE("wrapped scan: project(), the minimum version and what is set before project()") {
  const Scan found = scan("# set(CMAKE_TOOLCHAIN_FILE x)\n"
                          "cmake_minimum_required(VERSION 3.15...3.28)\n"
                          "#[[ project(fake)\n set(CMAKE_CXX_COMPILER g++) ]]\n"
                          "set(CMAKE_TOOLCHAIN_FILE \"${CMAKE_SOURCE_DIR}/vcpkg.cmake\")\n"
                          "SET (CMAKE_CXX_COMPILER clang++)\n"
                          "Project(demo LANGUAGES CXX)\n"
                          "set(CMAKE_C_COMPILER gcc)\n");
  CHECK(found.has_project);
  CHECK(found.min_version == "3.15");
  CHECK(found.set_before_project == Strings{"CMAKE_TOOLCHAIN_FILE", "CMAKE_CXX_COMPILER"});
}

TEST_CASE("wrapped scan: what is inside a block or a definition does not count") {
  const Scan found = scan("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)\n"
                          "  set(CMAKE_TOOLCHAIN_FILE vcpkg.cmake)\n"
                          "endif()\n"
                          "function(setup)\n  project(inner)\n  set(CMAKE_CXX_COMPILER x)\nendfunction()\n"
                          "message(\"project(no) ) #\")\n"
                          "set(OTHER [==[ ]] set(CMAKE_C_COMPILER cc) ]==])\n");
  CHECK_FALSE(found.has_project);
  CHECK_FALSE(found.min_version);
  CHECK(found.set_before_project.empty());

  CHECK(scan("if(A)\n  project(a)\nelse()\n  project(b)\nendif()\n").has_project);
}

TEST_CASE("wrapped: versions compare by number") {
  CHECK(newer("4.2", "4.1.2"));
  CHECK(newer("3.10", "3.9.6"));
  CHECK_FALSE(newer("3.5", "4.1.2"));
  CHECK_FALSE(newer("4.1", "4.1.0"));
  CHECK_FALSE(newer("4.1.2", "4.1.2-rc1"));
}

TEST_CASE("wrapped check: the errors of wrapped.md") {
  const auto error = [](const std::string& text, const std::string& version = "4.1.2") {
    auto result = check(text, "CMakeLists.txt", version);
    REQUIRE_FALSE(result.has_value());
    return result.error();
  };
  CHECK(check("cmake_minimum_required(VERSION 3.20)\nproject(x)\n", "CMakeLists.txt", "4.1.2"));

  const mud::Error none = error("add_executable(x main.cpp)\n");
  CHECK(none.message == "`CMakeLists.txt` has no project() call");
  CHECK(none.exit_code == mud::exit_usage);

  const mud::Error toolchain = error("set(CMAKE_TOOLCHAIN_FILE t.cmake)\nproject(x)\n");
  CHECK(toolchain.message == "`CMakeLists.txt` sets CMAKE_TOOLCHAIN_FILE before project(), which "
                             "would replace mud's toolchain file");
  CHECK(toolchain.help.find("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)") != std::string::npos);
  CHECK(toolchain.exit_code == mud::exit_usage);

  const mud::Error compiler = error("set(CMAKE_C_COMPILER gcc)\nproject(x)\n");
  CHECK(compiler.message ==
        "`CMakeLists.txt` sets CMAKE_C_COMPILER before project(), which would replace mud's compiler");

  const mud::Error version = error("cmake_minimum_required(VERSION 4.9)\nproject(x)\n");
  CHECK(version.message == "`CMakeLists.txt` requires CMake 4.9 or newer, and mud's CMake is 4.1.2");
  CHECK(version.help == "set MUD_CMAKE to a newer cmake");
  CHECK(version.exit_code == mud::exit_failure);
}

TEST_CASE("wrapped: the executables of a captured File API reply") {
  test::TempDir build;
  CHECK_FALSE(has_reply(build.path));
  CHECK_FALSE(executables(build.path));

  const fs::path reply = build.path / ".cmake" / "api" / "v1" / "reply";
  fs::create_directories(reply);
  for (const auto& entry : fs::directory_iterator(data / "reply")) {
    fs::copy_file(entry.path(), reply / entry.path().filename());
  }
  CHECK(query_file(build.path) ==
        build.path / ".cmake" / "api" / "v1" / "query" / "client-mud" / "codemodel-v2");
  CHECK(has_reply(build.path));

  auto found = executables(build.path);
  REQUIRE(found);
  REQUIRE(found->size() == 3); // the static library is not one
  CHECK((*found)[0].name == "app");
  CHECK((*found)[0].file == build.path / "app");
  CHECK((*found)[1].name == "tool");
  CHECK((*found)[1].file == build.path / "bin" / "demo-tool");
  CHECK((*found)[2].name == "unit");

  // Only the latest index file counts, and one without our reply means there is none.
  test::put(reply / "index-2026-12-18T20-06-41-0911.json", "{\"reply\": {}}");
  CHECK_FALSE(has_reply(build.path));
}

TEST_CASE("wrapped: the tests of a captured CTest list") {
  auto tests = parse_tests(test::get(data / "ctest.json"));
  REQUIRE(tests);
  REQUIRE(tests->size() == 2);
  CHECK((*tests)[0].name == "unit");
  CHECK((*tests)[0].command == "/work/build/unit");
  CHECK((*tests)[1].name == "with space");

  auto empty = parse_tests("{\"kind\": \"ctestInfo\", \"tests\": [{\"name\": \"t\"}]}");
  REQUIRE(empty);
  CHECK(empty->front().command.empty());
  CHECK_FALSE(parse_tests("not json"));
}
