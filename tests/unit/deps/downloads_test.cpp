// Downloads a configure makes itself: reading them from CMake's trace, which mud can give, and
// the error for those it cannot (interception.md, "Downloads during a configure").
#include "doctest/doctest.h"

#include <filesystem>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "deps/downloads.hpp"
#include "util/fs.hpp"

namespace fs = std::filesystem;

namespace {

// One line of a json-v1 trace, as CMake writes it.
std::string record(const std::string& cmd, const std::string& args, const std::string& file,
                   int line) {
  return R"({"args":[)" + args + R"(],"cmd":")" + cmd + R"(","file":")" + file +
         R"(","frame":2,"global_frame":2,"line":)" + std::to_string(line) +
         R"(,"line_end":2,"time":1797779040.67})" + "\n";
}

} // namespace

TEST_CASE("downloads: the file(DOWNLOAD) calls of a trace") {
  // Absolute on every system, with `/` as CMake writes paths.
  test::TempDir dir;
  const std::string b = dir.path.generic_string() + "/b";
  std::string trace =
      R"({"version":{"major":1,"minor":2}})" "\n" +
      record("project", R"("download","NONE")", "/p/CMakeLists.txt", 2) +
      record("file", R"("DOWNLOAD","https://e.org/a.tar.gz",")" + b + R"(/a.tar.gz","STATUS","s")",
             "/p/CMakeLists.txt", 3) +
      record("file", R"("WRITE","/b/DOWNLOAD.txt","x")", "/p/CMakeLists.txt", 4) +
      record("FILE",
             R"("DOWNLOAD","https://e.org/CPM.cmake",")" + b + R"(/cmake/CPM.cmake","EXPECTED_HASH","SHA256=ab")",
             "/p/cmake/get_cpm.cmake", 19) +
      record("file", R"("DOWNLOAD","https://e.org/m","rel/m","EXPECTED_MD5","cd")",
             "/p/CMakeLists.txt", 5) +
      record("file", R"("DOWNLOAD","https://e.org/check","STATUS","s")", "/p/CMakeLists.txt", 6) +
      record("file", R"("DOWNLOAD","file:///here/x","/b/x")", "/p/CMakeLists.txt", 7) +
      "not json DOWNLOAD\n";
  const std::vector<mud::Download> found = mud::traced_downloads(trace);
  REQUIRE(found.size() == 4);
  CHECK(found[0].url == "https://e.org/a.tar.gz");
  CHECK(found[0].destination == fs::path(b + "/a.tar.gz"));
  CHECK(found[0].hash.empty());
  CHECK(found[0].from == fs::path("/p/CMakeLists.txt"));
  CHECK(found[0].line == 3);
  CHECK(found[1].hash == "SHA256=ab");
  CHECK(found[1].line == 19);
  // A relative destination is not one mud can place; EXPECTED_MD5 is an MD5 hash.
  CHECK(found[2].destination.empty());
  CHECK(found[2].hash == "MD5=cd");
  // No destination at all: the URL is only checked.
  CHECK(found[3].destination.empty());
}

TEST_CASE("downloads: a FetchContent_Populate, at the call in the source's own files") {
  // CPM.cmake before 0.40, downloaded into the build folder, declares and populates.
  test::TempDir dir;
  const std::string src = dir.path.generic_string() + "/src";
  const std::string build = dir.path.generic_string() + "/build";
  const std::string trace =
      record("cpmaddpackage", R"("gh:TheLartians/PackageProject.cmake@1.11.1")",
             src + "/CMakeLists.txt", 28) +
      // As CPM.cmake 0.38.7 writes it, the details one quoted list.
      record("fetchcontent_declare",
             R"("PackageProject.cmake","GIT_REPOSITORY;https://github.com/TheLartians/PackageProject.cmake.git;GIT_TAG;v1.11.1")",
             build + "/cmake/CPM_0.38.7.cmake", 1000) +
      record("fetchcontent_populate", R"("PackageProject.cmake")",
             build + "/cmake/CPM_0.38.7.cmake", 1010) +
      record("FetchContent_Populate", R"("local","URL","file:///here/x.tar.gz")",
             src + "/CMakeLists.txt", 40);
  // Frames: CPMAddPackage at 1, inside it at 2 (record() writes frame 2 for every line).
  std::string framed = trace;
  const std::string first = "\"frame\":2,\"global_frame\":2";
  framed.replace(framed.find(first), first.size(), "\"frame\":1,\"global_frame\":1");
  // The last call is the top-level file's own, outside any CPMAddPackage.
  framed.replace(framed.rfind(first), first.size(), "\"frame\":1,\"global_frame\":1");
  const auto found = mud::traced_downloads(framed, {src}, build);
  REQUIRE(found.size() == 2);
  CHECK(found[0].populate == "PackageProject.cmake");
  CHECK(found[0].url == "https://github.com/TheLartians/PackageProject.cmake.git");
  CHECK(found[0].git);
  CHECK(found[0].ref == "v1.11.1");
  CHECK_FALSE(found[0].direct);
  CHECK(found[0].from == fs::path(src + "/CMakeLists.txt"));
  CHECK(found[0].line == 28);
  CHECK_FALSE(mud::can_provide(found[0], build));
  // The call names its source itself: no declaration, and a file:// URL is stopped too.
  CHECK(found[1].populate == "local");
  CHECK(found[1].direct);
  CHECK(found[1].url == "file:///here/x.tar.gz");
  CHECK_FALSE(found[1].git);
  const mud::Error error =
      mud::stopped_download_error("ppqsort", {found[1]}, src, build, true);
  CHECK(error.message.find("`local` with FetchContent_Populate from file:///here/x.tar.gz, at "
                           "CMakeLists.txt:40") != std::string::npos);
  CHECK(error.help.find("not one the call names itself") != std::string::npos);
  CHECK(error.help.find("`vendor`") != std::string::npos);
}

TEST_CASE("downloads: what a declared populate is answered with") {
  // The first declaration of a name is the one FetchContent keeps; URL_HASH and SOURCE_SUBDIR
  // come with it.
  const std::string trace =
      record("FetchContent_Declare",
             R"("Lib","URL","https://e.org/lib.tar.gz","URL_HASH","SHA256=ab","SOURCE_SUBDIR","_no_build_")",
             "/p/CMakeLists.txt", 3) +
      record("FetchContent_Declare", R"("lib","URL","https://e.org/other.tar.gz")",
             "/p/CMakeLists.txt", 4) +
      record("FetchContent_Populate", R"("Lib")", "/p/CMakeLists.txt", 5) +
      record("FetchContent_Declare", R"("md5","URL","https://e.org/m.zip","URL_MD5","cd")",
             "/p/CMakeLists.txt", 6) +
      record("fetchcontent_populate", R"("md5")", "/p/CMakeLists.txt", 7);
  const auto found = mud::traced_downloads(trace);
  REQUIRE(found.size() == 2);
  CHECK(found[0].url == "https://e.org/lib.tar.gz");
  CHECK(found[0].hash == "SHA256=ab");
  CHECK(found[0].subdir == "_no_build_");
  CHECK_FALSE(found[0].git);
  CHECK(found[0].line == 5);
  CHECK(found[1].hash == "MD5=cd");

  // A direct populate made on the way of CPMAddPackage: CPM.cmake takes CPM_<name>_SOURCE.
  std::string cpm_trace =
      record("CPMAddPackage", R"("NAME","ImGui","GITHUB_REPOSITORY","ocornut/imgui","DOWNLOAD_ONLY","YES")",
             "/p/cmake/vendor.cmake", 173) +
      record("FetchContent_Populate",
             R"("ImGui","SOURCE_DIR","/b/.cpm-cache/imgui","GIT_REPOSITORY;https://github.com/ocornut/imgui.git;GIT_TAG;v1.93.1")",
             "/p/cmake/CPM.cmake", 1222);
  const std::string outer = "\"frame\":2,\"global_frame\":2";
  cpm_trace.replace(cpm_trace.find(outer), outer.size(), "\"frame\":1,\"global_frame\":1");
  const auto via_cpm = mud::traced_downloads(cpm_trace);
  REQUIRE(via_cpm.size() == 1);
  CHECK(via_cpm[0].direct);
  CHECK(via_cpm[0].cpm);
  CHECK(via_cpm[0].url == "https://github.com/ocornut/imgui.git");
  CHECK(via_cpm[0].ref == "v1.93.1");
  CHECK(mud::cpm_source_variable("ImGui") == "CPM_ImGui_SOURCE");

  CHECK(mud::source_dir_variable("PackageProject.cmake") ==
        "FETCHCONTENT_SOURCE_DIR_PACKAGEPROJECT.CMAKE");
  CHECK(mud::populate_unsatisfied(
      "CMake Warning at FetchContent.cmake:2089 (message):\n"
      "  FETCHCONTENT_FULLY_DISCONNECTED is set to true, which requires the source directory"));
  CHECK_FALSE(mud::populate_unsatisfied("-- Configuring done"));
}

TEST_CASE("downloads: which mud gives to a configure") {
  test::TempDir dir;
  const fs::path build = dir.path / "build";
  const std::string sha256 = "SHA256=" + std::string(64, 'a');
  CHECK(mud::can_provide({"https://e", build / "cmake" / "CPM.cmake", sha256, {}, 1}, build));
  CHECK(mud::can_provide({"https://e", build / "x", "MD5=" + std::string(32, 'b'), {}, 1}, build));
  // Without a hash CMake downloads whatever is there; outside the build folder mud writes nothing.
  CHECK_FALSE(mud::can_provide({"https://e", build / "x", "", {}, 1}, build));
  CHECK_FALSE(mud::can_provide({"https://e", dir.path / "src" / "x", sha256, {}, 1}, build));
  CHECK_FALSE(mud::can_provide({"https://e", build / ".." / "x", sha256, {}, 1}, build));
  CHECK_FALSE(mud::can_provide({"https://e", {}, sha256, {}, 1}, build));
  CHECK_FALSE(mud::can_provide({"https://e", build / "x", "SHA256=short", {}, 1}, build));
  CHECK_FALSE(mud::can_provide({"https://e", build / "x", "CRC32=0a0a0a0a", {}, 1}, build));
}

TEST_CASE("downloads: the error names the download, where it was asked for and what to do") {
  const fs::path base = "/p";
  const std::vector<mud::Download> stopped = {
      {"https://e.org/pugixml.tar.gz", "/b/pugixml.tar.gz", "", "/p/CMake/Dependencies.cmake", 118},
      {"https://e.org/zlib.tar.gz", "/b/zlib.tar.gz", "", "/p/CMake/Dependencies.cmake", 140}};
  const mud::Error error =
      mud::stopped_download_error("ogre", stopped, base, "/b", false);
  CHECK(error.message ==
        "configuring `ogre` failed, and mud stopped a download it made: "
        "https://e.org/pugixml.tar.gz, at CMake/Dependencies.cmake:118, and 1 more");
  CHECK(error.help.find("EXPECTED_HASH") != std::string::npos);
  CHECK(error.help.find("set it in [cmake] options in mud.toml") != std::string::npos);
  CHECK(error.exit_code == mud::exit_failure);

  const mud::Error outside = mud::stopped_download_error(
      "x", {{"https://e", "/elsewhere/f", "SHA256=" + std::string(64, 'a'), "/p/a.cmake", 1}},
      base, "/b", true);
  CHECK(outside.message.find("and 1 more") == std::string::npos);
  CHECK(outside.help.find("only into the build folder, /b,") != std::string::npos);
}

TEST_CASE("downloads: a failure follows from a stopped download only when CMake's errors say so") {
  // arrayfire tries a download only to see whether it is online, and goes on without it.
  const mud::Download probe{"https://github.com/arrayfire/arrayfire/blob/v3.0.0/CMakeLists.txt",
                            "/b/probe", "", "/p/CMakeModules/AFconfigure_deps_vars.cmake", 8};
  const std::string later = "-- Found PkgConfig\n"
                            "CMake Error at CMakeModules/InternalUtils.cmake:10 (message):\n"
                            "  FFTW not found\n"
                            "Call Stack (most recent call first):\n"
                            "  CMakeLists.txt:264 (dependency_check)\n\n";
  CHECK_FALSE(mud::failure_follows(probe, later));
  // Named by its place, its URL, its destination, or as a download.
  CHECK(mud::failure_follows(probe, "CMake Error at CMakeModules/AFconfigure_deps_vars.cmake:8 "
                                    "(file):\n  bad\n"));
  CHECK_FALSE(mud::failure_follows(probe, "CMake Error at CMakeModules/AFconfigure_deps_vars.cmake:"
                                          "80 (message):\n  bad\n"));
  CHECK(mud::failure_follows(probe, "CMake Error at x.cmake:3 (message):\n  cannot read "
                                    "/b/probe\n"));
  CHECK(mud::failure_follows(probe, "CMake Error at x.cmake:3 (message):\n  Downloading "
                                    "pugixml failed\n"));
  CHECK(mud::failure_follows(probe, "CMake Error at x.cmake:3 (message):\n  no https://github.com/"
                                    "arrayfire/arrayfire/blob/v3.0.0/CMakeLists.txt\n"));
  // What a warning says is not the error's, nor what a sub-build prints after it (arrayfire's
  // FetchContent_Populate of forge, which also failed).
  CHECK_FALSE(mud::failure_follows(probe, "CMake Error at x.cmake:3 (message):\n  FFTW\n"
                                          "CMake Warning at y.cmake:1 (message):\n  Build will "
                                          "download Boost\n"));
  CHECK_FALSE(mud::failure_follows(
      probe, later + "[1/9] Creating directories for 'af_forge-populate'\r\n"
                     "[2/9] No download step for 'af_forge-populate'\r\n"
                     "CMake Error at CMakeModules/AFfetch_content.cmake:798 (message):\r\n"
                     "  Build step for af_forge failed: 1\r\n"
                     "Call Stack (most recent call first):\r\n"
                     "  CMakeModules/AFconfigure_deps_vars.cmake:115 (FetchContent_Populate)\r\n"));
  CHECK(mud::failure_follows(probe, "CMake Error at x.cmake:3 (message):\n  failed\n"
                                    "Call Stack (most recent call first):\n"
                                    "  CMakeModules/AFconfigure_deps_vars.cmake:8 (include)\n"));
  // No CMake error to tell by: as before, the download is the likely cause.
  CHECK(mud::failure_follows(probe, "-- Configuring incomplete\n"));
  // A FetchContent_Populate that was stopped fails the configure itself.
  mud::Download populate = probe;
  populate.populate = "af_forge";
  CHECK(mud::failure_follows(populate, later));
}

TEST_CASE("downloads: whether a source can make one") {
  test::TempDir dir;
  REQUIRE(mud::write_file(dir.path / "CMakeLists.txt", "project(x)\nadd_subdirectory(sub)\n"));
  REQUIRE(mud::write_file(dir.path / "sub" / "CMakeLists.txt", "message(hi)\n"));
  // A build folder and mud's own folder are not the source.
  REQUIRE(mud::write_file(dir.path / "out" / "CMakeCache.txt", ""));
  REQUIRE(mud::write_file(dir.path / "out" / "x.cmake", "file(DOWNLOAD a b)\n"));
  REQUIRE(mud::write_file(dir.path / ".mud" / "x.cmake", "file(DOWNLOAD a b)\n"));
  REQUIRE(mud::write_file(dir.path / "notes.txt", "DOWNLOAD\n"));
  CHECK_FALSE(mud::mentions_download(dir.path));
  REQUIRE(mud::write_file(dir.path / "cmake" / "get_cpm.cmake", "file(DOWNLOAD a b)\n"));
  CHECK(mud::mentions_download(dir.path));
}
