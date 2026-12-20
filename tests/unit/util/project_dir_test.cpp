#include "doctest/doctest.h"

#include <filesystem>
#include <string>

#include "test_support.hpp"
#include "util/project_dir.hpp"

namespace fs = std::filesystem;

TEST_CASE("prepare_project_dir creates .mud, and refuses a link wherever mud writes in it") {
  test::TempDir temp;
  const fs::path outside = temp.path / "outside";
  fs::create_directories(outside / "dev");
  test::put(outside / "dev" / "thesis.txt", "precious");
  test::put(outside / "file", "theirs");
  const fs::path root = temp.path / "project";
  fs::create_directory(root);

  REQUIRE(mud::prepare_project_dir(root).has_value());
  CHECK(fs::is_directory(fs::symlink_status(root / ".mud")));

  // Each of the paths mud writes or deletes in, made a link in turn.
  for (const char* path : {"gen", "toolchain", "build", "build/dev", "build/release",
                           "build/other", "build/dev/.mud-hook", "build/dev/.cmake",
                           "build/dev/.cmake/api/v1/query"}) {
    CAPTURE(path);
    fs::remove_all(root / ".mud");
    const fs::path link = root / ".mud" / path;
    fs::create_directories(link.parent_path());
    fs::create_directory_symlink(outside, link);
    const auto prepared = mud::prepare_project_dir(root);
    REQUIRE_FALSE(prepared.has_value());
    CHECK(prepared.error().message.starts_with("`.mud/" + std::string(path) + "` in " +
                                               root.string() + " is a symbolic link to "));
    CHECK(fs::is_symlink(fs::symlink_status(link)));
  }
  for (const char* path : {"lock", "mud.lock", "state.json"}) {
    CAPTURE(path);
    fs::remove_all(root / ".mud");
    fs::create_directory(root / ".mud");
    fs::create_symlink(outside / "file", root / ".mud" / path);
    const auto prepared = mud::prepare_project_dir(root);
    REQUIRE_FALSE(prepared.has_value());
    CHECK(prepared.error().message.starts_with("`.mud/" + std::string(path) + "` in "));
  }

  // .mud itself, and the project lock, which is taken only once .mud is ready.
  fs::remove_all(root / ".mud");
  fs::create_directory_symlink(outside, root / ".mud");
  const auto locked = mud::lock_project(root);
  REQUIRE_FALSE(locked.has_value());
  CHECK(locked.error().message.starts_with("`.mud` in " + root.string() + " is a symbolic link"));
  CHECK_FALSE(fs::exists(outside / "lock"));
  CHECK(test::get(outside / "dev" / "thesis.txt") == "precious");
  CHECK(test::get(outside / "file") == "theirs");
}
