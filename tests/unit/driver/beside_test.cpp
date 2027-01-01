// What is copied beside the programs of a build, and when: docs/contracts/manifest.md, "Files beside a
// program".
#include "driver/beside.hpp"

#include <chrono>
#include <filesystem>
#include <string>

#include "../util/test_support.hpp"
#include "doctest/doctest.h"

namespace fs = std::filesystem;

namespace {

// A package with one program, built where `program` says, and a file in assets/.
struct Built {
  test::TempDir temp;
  fs::path root = temp.path / "project";
  fs::path build = root / ".mud/build/dev";
  mud::Package package;

  explicit Built(const std::string& program) {
    const fs::path reply = build / ".cmake/api/v1/reply";
    fs::create_directories(reply);
    test::put(reply / "index-1.json",
              R"({"reply":{"client-mud":{"codemodel-v2":{"jsonFile":"codemodel.json"}}}})");
    test::put(reply / "codemodel.json", R"({"configurations":[{"targets":[{"jsonFile":"a.json"}]}]})");
    test::put(reply / "a.json", R"({"name":"bin_a","type":"EXECUTABLE","nameOnDisk":"a","artifacts":[{"path":")" +
                                    program + "\"}]}");
    fs::create_directories(root / "data/assets/deep");
    test::put(root / "data/assets/deep/one.txt", "one");
    test::put(root / "data/assets/.hidden", "");
    test::put(root / "keys.conf", "keys");
    mud::Target target;
    target.name = "a";
    target.cmake_name = "bin_a";
    target.files = {"data/assets", "keys.conf"};
    package.executables = {target};
  }
  void place() {
    const auto placed = mud::place_files({{&package, root}}, build);
    REQUIRE_MESSAGE(placed.has_value(), (placed ? std::string() : placed.error().message));
  }
};

void edit(const fs::path& file, const std::string& text) {
  test::put(file, text);
  fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(5));
}

} // namespace

TEST_CASE("beside: a file as a file, a folder as a folder, again only when edited") {
  Built b("bin/a");
  b.place();
  CHECK(test::get(b.build / "bin/assets/deep/one.txt") == "one");
  CHECK(test::get(b.build / "bin/keys.conf") == "keys");
  CHECK_FALSE(fs::exists(b.build / "bin/assets/.hidden"));

  // What the program writes there stays, until the project's own file is another.
  test::put(b.build / "bin/keys.conf", "mine");
  test::put(b.build / "bin/assets/saved.txt", "mine");
  b.place();
  CHECK(test::get(b.build / "bin/keys.conf") == "mine");
  edit(b.root / "keys.conf", "new");
  b.place();
  CHECK(test::get(b.build / "bin/keys.conf") == "new");

  // One that is missing comes back; one that the project has no more goes.
  fs::remove(b.build / "bin/keys.conf");
  b.place();
  CHECK(fs::exists(b.build / "bin/keys.conf"));
  fs::remove_all(b.root / "data/assets/deep");
  test::put(b.root / "data/assets/two.txt", "two");
  b.place();
  CHECK_FALSE(fs::exists(b.build / "bin/assets/deep"));
  CHECK(fs::exists(b.build / "bin/assets/two.txt"));
  CHECK(fs::exists(b.build / "bin/assets/saved.txt"));
  b.package.executables[0].files.clear();
  b.place();
  CHECK_FALSE(fs::exists(b.build / "bin/keys.conf"));
  CHECK(fs::exists(b.build / "bin/assets/saved.txt"));
}

TEST_CASE("beside: where build.cmake has put the program") {
  Built b("elsewhere/a");
  b.place();
  CHECK(fs::exists(b.build / "elsewhere/keys.conf"));
  CHECK_FALSE(fs::exists(b.build / "bin"));
}

#ifndef _WIN32
TEST_CASE("beside: links in a folder are what they lead to") {
  Built b("bin/a");
  fs::create_directories(b.temp.path / "outside");
  test::put(b.temp.path / "outside/far.txt", "far");
  fs::create_directory_symlink(b.temp.path / "outside", b.root / "data/assets/linked");
  fs::create_symlink("deep/one.txt", b.root / "data/assets/same.txt");
  fs::create_directory_symlink(".", b.root / "data/assets/round");
  b.place();
  CHECK(test::get(b.build / "bin/assets/linked/far.txt") == "far");
  CHECK(fs::is_regular_file(fs::symlink_status(b.build / "bin/assets/same.txt")));
  CHECK_FALSE(fs::exists(b.build / "bin/assets/round"));
}

TEST_CASE("beside: in a bundle the files are resources, and beside its program by links") {
  Built b("bin/a.app/Contents/MacOS/a");
  b.place();
  const fs::path contents = b.build / "bin/a.app/Contents";
  CHECK(test::get(contents / "Resources/assets/deep/one.txt") == "one");
  CHECK(fs::read_symlink(contents / "MacOS/assets") == "../Resources/assets");
  CHECK(test::get(contents / "MacOS/keys.conf") == "keys");
  CHECK_FALSE(fs::exists(b.build / "bin/keys.conf"));

  // A test is no bundle, and finds them beside itself.
  b.package.tests = {mud::Target{}};
  b.package.executables[0].files = {"keys.conf"};
  b.place();
  CHECK(fs::exists(b.build / "bin/keys.conf"));
  CHECK_FALSE(fs::is_symlink(contents / "MacOS/assets"));
  CHECK_FALSE(fs::exists(contents / "Resources/assets"));
}
#endif
