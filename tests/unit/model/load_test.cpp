// What a package takes from the disk: links to folders, and the folders its manifest names.
#include "doctest/doctest.h"

#include <filesystem>
#include <string>

#include "../util/test_support.hpp"
#include "helpers.hpp"

namespace fs = std::filesystem;
using model_test::Strings;

namespace {

const std::string package = "[package]\nname = \"game\"\nversion = \"0.1.0\"\n";

} // namespace

TEST_CASE("load: a link to a folder is a folder where targets are made") {
  test::TempDir temp;
  const fs::path root = temp.path / "game";
  test::put(root / "mud.toml", package);
  test::put(root / "src/main.cpp", "");
  test::put(temp.path / "shared/s.cpp", "");
  test::put(temp.path / "shared/inc/s.h", "");
  fs::create_directory_symlink("../../shared", root / "src/shared");
  fs::create_directory_symlink("../shared/inc", root / "include");
  // No folder of the conventions, so nobody asked for what is in it.
  fs::create_directory_symlink("../shared", root / "beside");

  auto p = mud::load_package(root);
  REQUIRE(p.has_value());
  REQUIRE(p->library.has_value());
  CHECK(p->library->sources == Strings{"src/shared/s.cpp"});
  CHECK(p->library->public_includes == Strings{"include"});

  // Until the manifest names it.
  test::put(root / "mud.toml", package + "[lib]\nsources = [\"beside/*.cpp\"]\n");
  p = mud::load_package(root);
  REQUIRE(p.has_value());
  CHECK(p->library->sources == Strings{"beside/s.cpp"});
}

TEST_CASE("load: `include` of [lib] names folders that exist") {
  test::TempDir temp;
  test::put(temp.path / "mud.toml",
            package + "[lib]\ninclude = [\"include\", \"inclde\"]\n");
  test::put(temp.path / "src/a.cpp", "");
  test::put(temp.path / "include/a.h", "");
  const auto p = mud::load_package(temp.path);
  REQUIRE_FALSE(p.has_value());
  CHECK(p.error().message ==
        "`include` of library `game` names a folder that does not exist: `inclde`");
  CHECK(p.error().exit_code == mud::exit_usage);

  fs::create_directory(temp.path / "inclde"); // an empty one is there
  CHECK(mud::load_package(temp.path).has_value());
}
