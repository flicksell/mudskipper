// An open build's record of what CMake found: src/driver/open.cpp. Rules: docs/contracts/wrapped.md,
// "Open and isolated builds".
#include "doctest/doctest.h"

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/driver.hpp"
#include "driver/uses.hpp"
#include "intercept/intercept.hpp"
#include "util/fs.hpp"

namespace fs = std::filesystem;

namespace {

// One event of CMakeFiles/CMakeConfigureLog.yaml, as CMake 4.5 writes it.
std::string event(const std::string& frames, const std::string& mode, const std::string& variable,
                  const std::string& name, const std::string& found) {
  return "  -\n    kind: \"find-v1\"\n    backtrace:\n" + frames + "    mode: \"" + mode +
         "\"\n    variable: \"" + variable +
         "\"\n    description: \"Path to a \\\"thing\\\".\"\n    settings:\n"
         "      SearchFramework: \"NEVER\"\n    names:\n      - \"" +
         name +
         "\"\n    candidate_directories:\n      - \"/opt/x/lib/\"\n    searched_directories:\n"
         "      - \"/usr/lib/\"\n    found: " +
         found + "\n    search_context:\n      ENV{PATH}:\n        - \"/usr/bin\"\n";
}

} // namespace

TEST_CASE("open: the finds of CMake's configure log are the project's own, the last result") {
  const std::string own = "      - \"cmake/Deps.cmake:3 (find_library)\"\n"
                          "      - \"CMakeLists.txt:4 (include)\"\n";
  const std::string log =
      "\n---\nevents:\n" + event(own, "library", "FOO_LIBRARY", "foo", "false") +
      event(own, "library", "FOO_LIBRARY", "foo", "\"/opt/x/lib/libfoo.a\"") +
      // Through the hook, which looks in the dependencies' folders first.
      event("      - \"/home/hook/mud-hook-1234.cmake:9:EVAL:1 (_find_path)\"\n" + own, "path",
            "BAR_INCLUDE_DIR", "bar.h", "false") +
      // Of CMake itself, of a find_package's module, and of a source outside the project.
      event("      - \"/opt/cmake/Modules/CMakeDetermineSystem.cmake:12 (find_program)\"\n"
            "      - \"CMakeLists.txt:2 (project)\"\n",
            "program", "CMAKE_UNAME", "uname", "\"/usr/bin/uname\"") +
      event("      - \"cmake/FindBaz.cmake:3 (find_library)\"\n"
            "      - \"CMakeLists.txt:9 (find_package)\"\n",
            "library", "BAZ_LIBRARY", "baz", "\"/opt/x/lib/libbaz.a\"") +
      event("      - \"../other/CMakeLists.txt:3 (find_library)\"\n", "library", "OTHER", "o",
            "false") +
      "  -\n    kind: \"try_compile-v1\"\n    backtrace:\n" + own + "    variable: \"HAVE_X\"\n...\n";
  const auto finds = mud::logged_finds(log);
  REQUIRE(finds.size() == 2);
  CHECK(finds[0].variable == "FOO_LIBRARY");
  CHECK(finds[0].kind == "library");
  CHECK(finds[0].names == std::vector<std::string>{"foo"});
  CHECK(finds[0].found == "/opt/x/lib/libfoo.a");
  CHECK(finds[1].variable == "BAR_INCLUDE_DIR");
  CHECK(finds[1].found.empty());
  CHECK(mud::logged_finds("").empty());
}

TEST_CASE("open: where a find's result comes from") {
  test::TempDir temp;
  const fs::path root = fs::weakly_canonical(temp.path) / "p";
  test::put(root / "third_party" / "foo" / "lib" / "libfoo.a", "");
  test::put(root / "build" / "CMakeCache.txt", "");
  test::put(root / "build" / "lib" / "libbuilt.a", "");
  const mud::Place vendored =
      mud::place_of(root, (root / "third_party" / "foo" / "lib" / "libfoo.a").generic_string());
  CHECK_FALSE(vendored.machine);
  CHECK(vendored.source == "the project: third_party/foo/lib/libfoo.a");
  CHECK(mud::place_of(root, (root / "build" / "lib" / "libbuilt.a").generic_string()).machine);
  // The project's own folder, and one whose name starts with two dots.
  CHECK_FALSE(mud::place_of(root, root.generic_string()).machine);
  CHECK(mud::place_of(root, (root / "..data" / "libfoo.a").generic_string()).source ==
        "the project: ..data/libfoo.a");
  const std::string outside = (root.parent_path() / "opt" / "lib" / "libx.a").generic_string();
  const mud::Place machine = mud::place_of(root, outside);
  CHECK(machine.machine);
  CHECK(machine.source == "this machine: " + (root.parent_path() / "opt").generic_string());
}

TEST_CASE("open: the words for what comes from the machine") {
  CHECK(mud::machine_use_text(0, 0).empty());
  CHECK(mud::machine_use_text(0, 1) == "1 file its configure downloads, with no hash");
  CHECK(mud::machine_use_text(1, 0) == "1 package from this machine");
  CHECK(mud::machine_use_text(3, 2) ==
        "3 packages from this machine and 2 files its configure downloads, with no hash");
}

TEST_CASE("open: a download without a hash is recorded with its place, once") {
  test::TempDir temp;
  const fs::path file = temp.path / "CMakeLists.txt";
  test::put(file, "file(DOWNLOAD https://example.com/a.h a.h)\n");
  test::put(temp.path / "other.cmake", "message(STATUS nothing)\n");
  CHECK(mud::download_sources({file, temp.path / "other.cmake"}) == std::vector<fs::path>{file});

  const std::string at = file.generic_string();
  // As --trace-format=json-v1 writes a call.
  const auto call = [&](const std::string& args, int line) {
    return R"({"args":[)" + args + R"(],"cmd":"file","file":")" + at +
           R"(","frame":2,"global_frame":2,"line":)" + std::to_string(line) +
           R"(,"time":1797779040.67})" + "\n";
  };
  const std::string trace =
      call(R"("DOWNLOAD","https://example.com/a.h","a.h")", 1) +
      call(R"("DOWNLOAD","https://example.com/a.h","a.h")", 2) +
      call(R"("DOWNLOAD","https://example.com/b.h","b.h","EXPECTED_HASH","SHA256=ab")", 3);
  REQUIRE(mud::record_downloads(temp.path, trace, temp.path, {}).has_value());
  const auto downloads = mud::recorded_downloads(temp.path);
  REQUIRE(downloads.size() == 1);
  CHECK(downloads[0].first == "https://example.com/a.h");
  CHECK(downloads[0].second == "CMakeLists.txt:1");
}

TEST_CASE("open: a preset's toolchain file counts only through a variable the user set") {
  test::TempDir temp;
  test::put(temp.path / "vcpkg" / "scripts" / "buildsystems" / "vcpkg.cmake", "");
  const auto preset = [&](const std::string& file) {
    test::put(temp.path / "CMakePresets.json",
              R"({"version": 3, "configurePresets": [{"name": "default", "toolchainFile": ")" +
                  file + "\"}]}");
  };
  preset("vcpkg/scripts/buildsystems/vcpkg.cmake"); // PrismLauncher's submodule
  CHECK(mud::find_project_toolchain(temp.path));
  CHECK_FALSE(mud::find_project_toolchain(temp.path, true));
  const test::ScopedEnv root("MUD_TEST_VCPKG_ROOT", (temp.path / "vcpkg").generic_string());
  preset("$env{MUD_TEST_VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake");
  CHECK(mud::find_project_toolchain(temp.path, true));
}

TEST_CASE("open: what reading a configure costs does not grow with its lookups") {
  test::TempDir temp;
  const fs::path root = fs::weakly_canonical(temp.path) / "p";
  const fs::path build = root / ".mud" / "build" / "dev";
  test::put(root / "CMakeLists.txt", "");
  // A module that looks for nothing, and one of the same kind of name that does.
  test::put(root / "cmake" / "FindOwn.cmake", "# find_library\nset(Own_FOUND TRUE)\n");
  test::put(root / "cmake" / "FindOther.cmake", "find_library(OTHER other)\n");
  test::put(build / "CMakeCache.txt",
            "CMAKE_HOME_DIRECTORY:INTERNAL=" + root.generic_string() + "\n");
  test::put(build / ".mud-hook" / "found.txt", "Own\nOther\nThreads\n.\n");
  const mud::PackageNamer namer;
  const auto cost = [&](int times) {
    std::string log;
    int index = 0;
    for (int i = 0; i < times; ++i) {
      for (const char* name : {"Own", "Other", "Threads"}) { // found, and CMake says not where
        log += R"({"index":)" + std::to_string(index++) + R"(,"depth":0,"kind":"find_package","name":")" +
               name + R"(","required":false,"quiet":true,"mode":"default","version":"",)" +
               R"("components":[],"url":"","ref":"","from":")" +
               (root / "CMakeLists.txt").generic_string() +
               R"(","answer":"machine","found":false,"targets":[],"reason":"","where":"","message":""})" +
               "\n";
      }
    }
    test::put(build / ".mud-hook" / "requests.jsonl", log);
    mud::project_files_changed();
    const auto before = mud::internal::work_done();
    const mud::Lookups lookups = mud::configured_lookups(build, namer);
    const auto after = mud::internal::work_done();
    REQUIRE(lookups.requests.size() == static_cast<std::size_t>(index));
    CHECK(lookups.requests[0].where == (root / "cmake" / "FindOwn.cmake").generic_string());
    CHECK(lookups.requests[1].where.empty());
    CHECK(lookups.requests[1].found);
    return mud::internal::Work{after.files_read - before.files_read,
                               after.trees_walked - before.trees_walked,
                               after.indexes_read - before.indexes_read};
  };
  const auto once = cost(1);
  CHECK(once.trees_walked == 1);
  CHECK(once.indexes_read == 0); // the caller's is used
  CHECK(cost(40) == once);
}

TEST_CASE("open: a project's folders are gone through once between two configures") {
  test::TempDir temp;
  test::put(temp.path / "CMakeLists.txt", "");
  const auto walks = [] { return mud::internal::work_done().trees_walked; };
  const auto before = walks();
  CHECK(mud::project_cmake_files(temp.path).size() == 1);
  test::put(temp.path / "cmake" / "Made.cmake", "");
  CHECK(mud::project_cmake_files(temp.path).size() == 1);
  CHECK(walks() == before + 1);
  mud::project_files_changed();
  CHECK(mud::project_cmake_files(temp.path).size() == 2);
  CHECK(walks() == before + 2);
}

TEST_CASE("open: an edit of a file whose downloads were traced is seen") {
  test::TempDir temp;
  const fs::path file = temp.path / "CMakeLists.txt";
  const fs::path hook = temp.path / "hook";
  test::put(file, "file(DOWNLOAD x y)\n");
  CHECK_FALSE(mud::traced_file_edited(hook)); // nothing was recorded
  REQUIRE(mud::record_downloads(hook, "", temp.path, {file, temp.path / "gone.cmake"}));
  const auto recorded = fs::last_write_time(hook / mud::downloads_file);
  fs::last_write_time(file, recorded - std::chrono::seconds(1));
  CHECK_FALSE(mud::traced_file_edited(hook));
  fs::last_write_time(file, recorded + std::chrono::seconds(1));
  CHECK(mud::traced_file_edited(hook));
}
