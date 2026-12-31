// What `mud install` puts where, and how the users of a library find what it links:
// docs/contracts/install.md.
#include "gen/install.hpp"

#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "gen/gen.hpp"

namespace {

mud::Package library(const std::vector<std::string>& includes) {
  mud::Package package;
  package.manifest.name = "greet";
  package.manifest.version = "1.2.0-rc.1";
  package.manifest.cpp = 20;
  mud::Target target;
  target.kind = mud::TargetKind::library;
  target.name = target.cmake_name = "greet";
  target.sources = {"src/greet.cpp"};
  target.public_includes = includes;
  package.library = target;
  return package;
}

std::vector<std::string> shown(const std::vector<mud::InstallFile>& files) {
  std::vector<std::string> out;
  for (const mud::InstallFile& one : files) out.push_back(one.file + " > " + one.folder);
  return out;
}

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

using Lines = std::vector<std::string>;

} // namespace

TEST_CASE("install: headers go below include as they are below their folder") {
  const Lines files = {".git/a.h",         "LICENSE",         "include/.b.hpp", "include/a.hpp",
                       "include/x/Dense",  "include/x/a.cpp", "include/x/c.inl", "include2/d.h",
                       "readme.h.md",      "src/greet.cpp",   "tests/t.hpp",     "top.H"};
  CHECK(shown(mud::installed_headers(library({"include"}), files)) ==
        Lines{"include/a.hpp > include", "include/x/Dense > include/x", "include/x/c.inl > include/x"});
  // The project's own folder holds more than headers.
  CHECK(shown(mud::installed_headers(library({"."}), files)) ==
        Lines{"include/a.hpp > include/include", "include/x/c.inl > include/include/x",
              "include2/d.h > include/include2", "top.H > include"});
  CHECK(mud::installed_headers(mud::Package{}, files).empty());
}

TEST_CASE("install: the licence files at the root") {
  const Lines files = {"COPYING.LESSER", "LICENSE-MIT", "License.txt", "NOTICE", "docs/LICENSE",
                       "license.cpp", "notice.h", "src/a.cpp"};
  const std::string to = " > share/licenses/greet";
  CHECK(shown(mud::installed_licences(library({"include"}), files)) ==
        Lines{"COPYING.LESSER" + to, "LICENSE-MIT" + to, "License.txt" + to, "NOTICE" + to});
}

TEST_CASE("install: a library that users have no CMake package of") {
  const std::string by_module = mud::find_by_hand("", "ffi 3.4", {"ffi::ffi"}, {"libffi"}, "ffi.h", {"ffi"});
  CHECK(contains(by_module, "pkg_check_modules(${CMAKE_FIND_PACKAGE_NAME}_ffi QUIET IMPORTED_TARGET \"libffi\")"));
  CHECK_FALSE(contains(by_module, "find_library"));
  CHECK_FALSE(contains(by_module, "find_package"));

  const std::string by_name = mud::find_by_hand("stb-x", "stb-x 2", {"stb-x::stb-x"}, {}, "stb.h", {"a", "b"});
  CHECK(contains(by_name, "find_package(\"stb-x\" QUIET)\nif(NOT TARGET \"stb-x::stb-x\")\n"));
  CHECK(contains(by_name, "find_path(${CMAKE_FIND_PACKAGE_NAME}_stb_x_INCLUDE_DIR NAMES \"stb.h\")"));
  CHECK(contains(by_name, "_stb_x_LIBRARY_2 NAMES \"b\")"));
  CHECK(contains(by_name, "it needs stb-x 2, which was not found"));
  // Nothing to look for is not found, and nothing is wanted of what links nothing.
  CHECK(contains(mud::find_by_hand("", "x", {"x::x"}, {}, "", {}), "if(NOT (FALSE))"));
  CHECK(mud::find_by_hand("x", "x", {}, {}, "x.h", {}).empty());
}

TEST_CASE("install: the rules are switched on by mud install alone, before the script") {
  mud::Package package = library({"include"});
  package.script = "build.cmake";
  const std::string text = mud::generate(package).files.at("CMakeLists.txt");
  const std::size_t rules = text.find(
      "if(MUD_INSTALL)\n  include(\"${CMAKE_CURRENT_LIST_DIR}/${MUD_PROFILE}/mud-install.cmake\")\nendif()\n");
  REQUIRE(rules != std::string::npos);
  CHECK(rules < text.find("build.cmake\")"));
  // Not in the form for a package built as a dependency, which has rules of its own.
  CHECK_FALSE(contains(mud::generate_installable(package).files.at("CMakeLists.txt"), "MUD_INSTALL"));

  mud::InstallData data;
  data.headers = {{"include/a b$.hpp", "include"}};
  data.dependencies = {{"fmt 12", {"fmt::fmt"}, "find_dependency(\"fmt\")\n", {"fmt"}, {}}};
  const std::string install = mud::install_text(package, data);
  CHECK(contains(install, "set(_mud_version \"1.2.0\")\n"));
  CHECK(contains(install, "set(_mud_features \"cxx_std_20\")\n"));
  CHECK(contains(install, "set(_mud_dependency_0_config \"find_dependency(\\\"fmt\\\")\\n\")\n"));
  CHECK(contains(install, "_mud_install_header(\"${MUD_PROJECT_DIR}/include/a b\\$.hpp\" \"include\")\n"));
}
