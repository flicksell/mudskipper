// Rules of generated-cmake.md that the golden cases do not pin down on their own.
#include <string>

#include "doctest/doctest.h"
#include "gen/gen.hpp"

namespace {

mud::Package header_only_package() {
  mud::Package package;
  package.manifest.name = "hdr";
  package.manifest.version = "1.0.0+build.7";
  mud::Target lib;
  lib.kind = mud::TargetKind::library;
  lib.name = "hdr";
  lib.cmake_name = "hdr";
  lib.lib_type = mud::LibType::header_only;
  lib.public_includes = {"include"};
  lib.private_includes = {"src"};
  package.library = lib;
  return package;
}

std::string cmake_lists(const mud::Package& package) {
  return mud::generate(package).files.at("CMakeLists.txt");
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("generate is deterministic") {
  const mud::Package package = header_only_package();
  CHECK(cmake_lists(package) == cmake_lists(package));
}

TEST_CASE("a package without sources enables CXX") {
  CHECK(contains(cmake_lists(header_only_package()), "LANGUAGES CXX)\n"));
}

TEST_CASE("build metadata is stripped from the project version") {
  const std::string text = cmake_lists(header_only_package());
  CHECK(contains(text, "project(hdr VERSION 1.0.0 LANGUAGES"));
  CHECK(contains(text, "set(MUD_PACKAGE_VERSION \"1.0.0+build.7\")"));
}

TEST_CASE("a header-only library is INTERFACE only") {
  const std::string text = cmake_lists(header_only_package());
  CHECK(contains(text, "add_library(hdr INTERFACE)\n"));
  CHECK(contains(text, "  INTERFACE \"${MUD_PROJECT_DIR}/include\"\n"));
  CHECK_FALSE(contains(text, "PRIVATE \"${MUD_PROJECT_DIR}/src\""));
  CHECK_FALSE(contains(text, "PUBLIC"));
  CHECK_FALSE(contains(text, "WHOLE_ARCHIVE"));
  // [build] settings are private to the package: none of them go on the library itself.
  CHECK_FALSE(contains(text, "target_compile_options(hdr"));
  CHECK_FALSE(contains(text, "target_compile_definitions(hdr"));
  CHECK(contains(text, "set(MUD_BINS \"\")\n"));
}

TEST_CASE("values are escaped for CMake") {
  mud::Package package = header_only_package();
  package.manifest.defines = {"A=\"x\\y\"", "B=$HOME;${X}", "C=line\nnext\ttab"};
  package.script = "cmake/a;b $c.cmake";
  const std::string text = cmake_lists(package);
  CHECK(contains(text, R"( "A=\"x\\y\"" "B=\$HOME\;\${X}" "C=line\nnext\ttab")"));
  // include() takes one value, not a list, so ';' stays as it is.
  CHECK(contains(text, R"(include("${MUD_PROJECT_DIR}/cmake/a;b \$c.cmake"))"));
}

TEST_CASE("the shared library is linked by name, not whole") {
  mud::Package package = header_only_package();
  package.library->lib_type = mud::LibType::shared_lib;
  package.library->sources = {"src/a.cpp"};
  mud::Target bin;
  bin.name = "tool";
  bin.cmake_name = "bin_tool";
  bin.sources = {"src/main.cpp"};
  package.executables = {bin};
  const std::string text = cmake_lists(package);
  CHECK(contains(text, "add_library(hdr SHARED\n"));
  CHECK(contains(text, "target_link_libraries(bin_tool PRIVATE hdr)\n"));
}
