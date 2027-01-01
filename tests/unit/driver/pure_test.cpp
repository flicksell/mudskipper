// From a CMake project to none: src/driver/description.cpp, compare.cpp, cmake_files.cpp,
// pure_writer.cpp and the text helpers of pure.cpp. Rules: docs/contracts/pure.md.
#include "doctest/doctest.h"

#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "../util/test_support.hpp"
#include "driver/cmake_files.hpp"
#include "driver/compare.hpp"
#include "driver/description.hpp"
#include "driver/pure.hpp"
#include "driver/pure_writer.hpp"
#include "manifest/manifest.hpp"

namespace fs = std::filesystem;
using Words = std::vector<std::string>;
using Kind = mud::BuildTarget::Kind;

namespace {

mud::CMakePlace at(std::size_t line, const std::string& command) { return {"CMakeLists.txt", line, command}; }

mud::BuildItem item(const std::string& text, std::size_t line = 1,
                    const std::string& command = "target_compile_definitions") {
  return {text, {at(line, command)}};
}

mud::CompileGroup group(const std::string& language, const std::string& standard) {
  mud::CompileGroup out;
  out.language = language;
  out.standard = standard;
  out.named_standard = true;
  return out;
}

mud::BuildTarget target(const std::string& name, Kind kind, const Words& sources, mud::CompileGroup compiled) {
  mud::BuildTarget out;
  out.kind = kind;
  out.id = name + "-id";
  out.name = name;
  out.output = name;
  out.folder = ".";
  out.groups.push_back(std::move(compiled));
  for (const std::string& source : sources) out.sources.push_back({source, false, 0, {}});
  return out;
}

// A program that links a library, as a CMake project and as mud makes them.
struct Pair {
  mud::BuildDescription cmake;
  mud::BuildDescription pure;

  Pair() {
    cmake.targets.push_back(target("image", Kind::static_library, {"src/a.cpp", "src/b.cpp"}, group("CXX", "17")));
    cmake.targets.push_back(target("viewer", Kind::program, {"app/viewer.cpp"}, group("CXX", "17")));
    cmake.targets[1].uses = {"image-id"};
    pure.targets.push_back(target("game", Kind::static_library, {"src/a.cpp", "src/b.cpp"}, group("CXX", "17")));
    pure.targets.push_back(target("bin_viewer", Kind::program, {"app/viewer.cpp"}, group("CXX", "17")));
    pure.targets[1].output = "viewer";
    pure.targets[1].uses = {"game-id"};
    for (mud::BuildTarget& each : pure.targets) each.from = {{".mud/pure/gen/CMakeLists.txt", 9, "add_library"}};
  }
  Words differences(const mud::CompareHelp& help = {}) const {
    return mud::compare_builds(cmake, pure, help).differences;
  }
};

mud::Systems on(const Words& condition, bool parentheses = false) { return mud::systems_of(condition, parentheses); }

std::string tables(const mud::Systems& systems) {
  std::string out;
  for (const std::string& name : systems.tables()) out += (out.empty() ? "" : " ") + name;
  return (systems.everywhere() ? "all" : out.empty() ? "none" : out) + (systems.certain() ? "" : "?");
}

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

// --- Conditions ---------------------------------------------------------------------------------

TEST_CASE("pure: the systems a condition holds on") {
  CHECK(tables(on({"WIN32"})) == "windows");
  CHECK(tables(on({"MSVC"})) == "windows");
  CHECK(tables(on({"APPLE"})) == "macos");
  CHECK(tables(on({"UNIX"})) == "unix");
  CHECK(tables(on({"NOT", "WIN32"})) == "unix");
  CHECK(tables(on({"UNIX", "AND", "NOT", "APPLE"})) == "linux");
  CHECK(tables(on({"WIN32", "OR", "APPLE"})) == "windows macos");
  CHECK(tables(on({"WIN32", "OR", "UNIX"})) == "all");
  CHECK(tables(on({"CMAKE_SYSTEM_NAME", "STREQUAL", "Linux"})) == "linux");
  CHECK(tables(on({"${CMAKE_SYSTEM_NAME}", "MATCHES", "Darwin|Linux"})) == "unix");
  CHECK(tables(on({"CMAKE_SYSTEM_NAME", "STREQUAL", "AIX"})) == "none");
  // What depends on something else is not decided, but for the systems it cannot be.
  CHECK(tables(on({"WIN32", "AND", "USE_ASIO"})) == "windows?");
  CHECK_FALSE(on({"USE_ASIO"}).certain());
  CHECK_FALSE(on({"TARGET", "foo"}).certain());
  CHECK_FALSE(on({"CMAKE_VERSION", "VERSION_LESS", "3.20"}).certain());
  CHECK_FALSE(on({"NOT", "WIN32", "AND", "APPLE"}, true).certain()); // NOT (WIN32 AND APPLE)?
  CHECK(tables(mud::systems_of({"WIN32", "AND", "TESTS"}, false, {{"TESTS", true}})) == "windows");
  CHECK(tables(mud::systems_of({"TESTS"}, false, {{"TESTS", false}})) == "none");
}

TEST_CASE("pure: the commands of a CMake file and the conditions around them") {
  const auto commands = mud::read_script("a()\n"
                                         "if(WIN32)\n  b(one \"two three\")\n"
                                         "elseif(APPLE)\n  c()\n"
                                         "else()\n  d()\n  if(NOT WIN32)\n    e()\n  endif()\nendif()\n"
                                         "f( # note\n  x)\n",
                                         "sub/CMakeLists.txt");
  Words seen;
  for (const auto& command : commands) seen.push_back(command.name + ":" + std::to_string(command.line) + " " + tables(command.systems));
  CHECK(seen == Words{"a:1 all", "b:3 windows", "c:5 macos", "d:7 linux", "e:9 linux", "f:12 all"});
  CHECK(commands[1].args == Words{"one", "two three"});
  CHECK(commands[1].condition == "if(WIN32)");
  CHECK(commands[3].condition == "else of if(WIN32)");
  CHECK(commands[1].text == "b(one \"two three\")");
  CHECK(commands[5].file == "sub/CMakeLists.txt");
}

TEST_CASE("pure: the files that a command names") {
  const Words files = {"lib/a.cpp", "lib/win/b.cpp", "lib/win/c.cpp", "src/a.cpp", "src/only.cpp"};
  CHECK(mud::named_file("a.cpp", "lib/CMakeLists.txt", files) == "lib/a.cpp");
  CHECK(mud::named_file("../src/a.cpp", "lib/CMakeLists.txt", files) == "src/a.cpp");
  CHECK(mud::named_file("${CMAKE_CURRENT_SOURCE_DIR}/a.cpp", "lib/CMakeLists.txt", files) == "lib/a.cpp");
  CHECK(mud::named_file("${CMAKE_SOURCE_DIR}/src/a.cpp", "lib/CMakeLists.txt", files) == "src/a.cpp");
  CHECK(mud::named_file("${SRC}/only.cpp", "lib/CMakeLists.txt", files) == "src/only.cpp");
  CHECK(mud::named_file("${SRC}/zz.cpp", "lib/CMakeLists.txt", files).empty());
  CHECK(mud::named_file("${CMAKE_BINARY_DIR}/a.cpp", "CMakeLists.txt", files).empty());
  CHECK(mud::named_file("../../etc/passwd", "lib/CMakeLists.txt", files).empty());
  CHECK(mud::matched_files("win/*.cpp", "lib/CMakeLists.txt", files, false) == Words{"lib/win/b.cpp", "lib/win/c.cpp"});
  CHECK(mud::matched_files("*.cpp", "lib/CMakeLists.txt", files, false) == Words{"lib/a.cpp"});
  CHECK(mud::matched_files("*.cpp", "lib/CMakeLists.txt", files, true).size() == 3);
}

// --- Words of a build ---------------------------------------------------------------------------

TEST_CASE("pure: flags, standards and versions") {
  CHECK(mud::command_words("-g  -DX=\"a b\" '-Dy=1'") == Words{"-g", "-DX=a b", "-Dy=1"});
  CHECK(mud::command_words("/IC:\\src\\a /W3") == Words{"/IC:\\src\\a", "/W3"});
  bool extensions = true;
  CHECK(mud::standard_of("-std=gnu++1z", extensions) == "17");
  CHECK(extensions);
  CHECK(mud::standard_of("-std:c++20", extensions) == "20");
  CHECK_FALSE(extensions);
  CHECK(mud::standard_of("-std=c11", extensions) == "11");
  CHECK(mud::standard_of("-std:clatest", extensions) == "latest");
  CHECK(mud::standard_of("-fno-rtti", extensions).empty());
  for (const char* flag : {"-Wall", "-Werror=foo", "-O3", "-g", "/W4", "/Od", "-fPIC", "-arch arm64", "/utf-8",
                           "-Wl,-rpath,/x", "-mmacosx-version-min=12"}) {
    CAPTURE(flag);
    CHECK(mud::is_idle_flag(flag));
  }
  for (const char* flag : {"-fno-rtti", "-mavx2", "/MTd", "-ffast-math", "-fsanitize=address", "-Wl,--wrap=malloc", "/GR-"}) {
    CAPTURE(flag);
    CHECK_FALSE(mud::is_idle_flag(flag));
  }
  CHECK(mud::package_version("1.2") == "1.2.0");
  CHECK(mud::package_version("2024.01.5.9") == "2024.1.5");
  CHECK(mud::package_version("3") == "3.0.0");
  CHECK(mud::package_version("").empty());
  CHECK(mud::package_version("v1").empty());
  CHECK(mud::linked_name("/usr/lib/x86_64-linux-gnu/libssl.so.3") == "ssl");
  CHECK(mud::linked_name("-lz") == "z");
  CHECK(mud::linked_name("ws2_32.lib") == "ws2_32");
  CHECK(mud::linked_name("libcurl.lib") == mud::linked_name("/store/curl/lib/libcurl.lib"));
  CHECK(mud::linked_name("-framework Cocoa") == "-framework Cocoa");
}

TEST_CASE("pure: the tests that CTest's files register") {
  test::TempDir temp;
  test::put(temp.path / "CTestTestfile.cmake",
            "add_test(one \"/b/viewer\" \"--check\" \"a b\")\n"
            "set_tests_properties(one PROPERTIES  WORKING_DIRECTORY \"/p/data\" _BACKTRACE_TRIPLES "
            "\"/p/CMakeLists.txt;27;add_test;/p/CMakeLists.txt;0;\")\n"
            "subdirs(\"sub\")\n");
  test::put(temp.path / "sub" / "CTestTestfile.cmake",
            "include(\"" + (temp.path / "sub" / "cases[1]_include.cmake").generic_string() + "\")\n");
  test::put(temp.path / "sub" / "cases[1]_include.cmake",
            "if(EXISTS \"x\")\n  include(\"cases[1]_tests.cmake\")\nelse()\n"
            "  add_test(cases_NOT_BUILT cases_NOT_BUILT)\nendif()\n");
  const auto tests = mud::read_tests(temp.path);
  REQUIRE(tests.size() == 2);
  CHECK(tests[0].args == Words{"/b/viewer", "--check", "a b"});
  CHECK(tests[0].from.line == 27);
  CHECK(tests[0].properties.at("WORKING_DIRECTORY") == "/p/data");
  CHECK_FALSE(tests[0].properties.contains("_BACKTRACE_TRIPLES"));
  CHECK(tests[1].discovered);
  CHECK(tests[1].target == "cases");
}

// --- The comparison -----------------------------------------------------------------------------

TEST_CASE("pure: two builds of the same things do not differ") {
  Pair pair;
  CHECK(pair.differences().empty());
  const auto result = mud::compare_builds(pair.cmake, pair.pure);
  CHECK(result.programs == 1);
  CHECK(result.sources == 3);
  // A source may move from a library into the one program that links it, and the other way round.
  pair.pure.targets[1].sources.push_back(pair.pure.targets[0].sources.back());
  pair.pure.targets[0].sources.pop_back();
  CHECK(pair.differences().empty());
}

TEST_CASE("pure: what differs in how files are compiled") {
  Pair pair;
  pair.cmake.targets[1].groups[0].defines = {item("USE_SSL"), item("MAX=64")};
  pair.pure.targets[1].groups[0].defines = {item("MAX=32"), item("_CRT_SECURE_NO_WARNINGS=")};
  CHECK(pair.differences() ==
        Words{"`viewer`: the CMake build defines `MAX=64`, the mud.pure.toml build `MAX=32`",
              "`viewer`: the CMake build defines `USE_SSL`, the mud.pure.toml build does not"});
  pair.cmake.targets[1].groups[0].defines = {item("ON=1")}; // as `ON` alone
  pair.pure.targets[1].groups[0].defines = {item("ON")};
  CHECK(pair.differences().empty());

  // The same of several targets is one line.
  for (mud::BuildTarget& each : pair.cmake.targets) each.groups[0].flags = {item("-fno-rtti")};
  CHECK(pair.differences() == Words{"`image` and `viewer`: the CMake build passes `-fno-rtti`, the mud.pure.toml build does not"});
  for (mud::BuildTarget& each : pair.cmake.targets) each.groups[0].flags.clear();

  for (mud::BuildTarget& each : pair.pure.targets) each.groups[0].standard = "20";
  CHECK(pair.differences() == Words{"`image` and `viewer`: C++17 in the CMake build, C++20 in the mud.pure.toml build"});
  // A project that names none has the compiler's, and a newer one is no surprise to it.
  for (mud::BuildTarget& each : pair.cmake.targets) each.groups[0].named_standard = false;
  CHECK(pair.differences().empty());
}

TEST_CASE("pure: a difference of single files names them") {
  Pair pair;
  mud::CompileGroup fast = group("CXX", "17");
  fast.flags = {item("-mavx2")};
  pair.cmake.targets[0].groups.push_back(fast);
  pair.cmake.targets[0].sources[1].group = 1;
  CHECK(pair.differences() == Words{"`image`, in src/b.cpp: the CMake build passes `-mavx2`, the mud.pure.toml build does not"});
  pair.cmake.targets[0].groups[1] = group("C", "11");
  CHECK(pair.differences() == Words{"`image`, in src/b.cpp: compiled as C in the CMake build, as C++ in the mud.pure.toml build"});
}

TEST_CASE("pure: include folders, and one that hides a header of the system") {
  Pair pair;
  pair.cmake.targets[1].groups[0].includes = {item("third_party/stb"), item("<build>/gen")};
  CHECK(pair.differences() == Words{"`viewer`: the CMake build has the include folder `third_party/stb/`, the mud.pure.toml build does not"});
  pair.cmake.targets[1].groups[0].includes.clear();
  pair.pure.targets[1].groups[0].includes = {item("src")}; // mud's own
  CHECK(pair.differences().empty());
  mud::CompareHelp help;
  help.system_header = [](const std::string& folder) { return folder == "src" ? "src/getopt.h" : ""; };
  CHECK(pair.differences(help) ==
        Words{"`viewer`: with the include folder `src/`, which only the mud.pure.toml build has, `src/getopt.h` takes the place of the system's `<getopt.h>`"});
  // For `#include "x.h"` alone it hides nothing, and is as good as the folder of the CMake build.
  pair.pure.targets[1].groups[0].includes.clear();
  pair.pure.targets[1].groups[0].quoted = {item("src")};
  CHECK(pair.differences(help).empty());
  pair.cmake.targets[1].groups[0].includes = {item("src")};
  CHECK(pair.differences(help).empty());
}

TEST_CASE("pure: definitions that come with a library of another are not the project's") {
  Pair pair;
  pair.cmake.targets[1].groups[0].defines = {item("FMT_SHARED", 3, "target_link_libraries")};
  CHECK(pair.differences().empty());
  // One that a library of the project gives to its users is.
  pair.cmake.targets[0].groups[0].defines = {item("FMT_SHARED")};
  CHECK(pair.differences() == Words{"`image` and `viewer`: the CMake build defines `FMT_SHARED`, the mud.pure.toml build does not"});
}

TEST_CASE("pure: a program that links all the libraries now gets their definitions") {
  Pair pair;
  pair.cmake.targets[0].groups[0].defines = {item("IMAGE_API")};
  pair.pure.targets[0].groups[0].defines = {item("IMAGE_API")};
  pair.pure.targets[1].groups[0].defines = {item("IMAGE_API", 9, "target_link_libraries")};
  CHECK(pair.differences() == Words{"`viewer`: the mud.pure.toml build defines `IMAGE_API`, the CMake build does not"});
  pair.cmake.targets[1].uses.clear();
  CHECK(pair.differences().empty());
}

TEST_CASE("pure: sources, programs and libraries that one build lacks") {
  Pair pair;
  pair.cmake.targets[0].sources.push_back({"src/c.cpp", false, 0, {}});
  pair.cmake.targets[0].sources.push_back({"gen/parser.cpp", true, 0, {}});
  pair.pure.targets[1].sources.push_back({"src/extra.cpp", false, 0, {}});
  pair.cmake.targets.push_back(target("tool", Kind::program, {"tool.cpp"}, group("CXX", "17")));
  pair.cmake.targets.push_back(target("old", Kind::static_library, {"old/a.c", "old/b.c", "old/c.c", "old/d.c"}, group("C", "11")));
  CHECK(pair.differences() ==
        Words{"`tool`: the CMake build makes this program, the mud.pure.toml build does not",
              "`image`: the CMake build compiles src/c.cpp, the mud.pure.toml build does not",
              "`image`: the CMake build generates and compiles parser.cpp, the mud.pure.toml build does not",
              "`old`: the mud.pure.toml build has nothing of this library, which the CMake build makes from old/a.c, old/b.c and 2 more",
              "`viewer`: the mud.pure.toml build compiles src/extra.cpp, the CMake build does not"});
}

TEST_CASE("pure: libraries by name or by package") {
  Pair pair;
  pair.cmake.targets[1].linked = {item("/usr/lib/libssl.so.3"), item("-ldl"), item("/usr/lib/libz.so"), item("/m/libfmtd.a")};
  pair.pure.targets[1].linked = {item("/store/openssl/lib/libssl.a"), item("/store/fmt/lib/libfmt.a")};
  CHECK(pair.differences() == Words{"`viewer`: the CMake build links `z`, the mud.pure.toml build does not"});
  pair.cmake.targets[1].linked = {item("/store/b/libnew.a")};
  pair.pure.targets[1].linked = {item("/store/a/libold.a")};
  mud::CompareHelp help;
  help.package = [](const std::string&) { return std::string("lib"); };
  CHECK(pair.differences(help).empty());
  // One library whose name ends in numbers.
  pair.cmake.targets[1].linked = {item("/m/lib/liblua5.4.dylib"), item("-lusb-1.0")};
  pair.pure.targets[1].linked = {item("/store/lua/lib/liblua5.4.a"), item("/store/usb/lib/libusb-1.0.a")};
  CHECK(pair.differences() == Words{});
}

TEST_CASE("pure: a test that is not called as the program it starts") {
  Pair pair;
  // The program `viewer` and the test `viewer`, which starts viewer-test.
  pair.cmake.targets.push_back(target("viewer-test", Kind::program, {"tests/a.cpp"}, group("CXX", "17")));
  pair.pure.targets.push_back(target("test_viewer", Kind::program, {"tests/a.cpp"}, group("CXX", "17")));
  pair.pure.targets[2].from = pair.pure.targets[1].from;
  mud::BuildTest test;
  test.name = "viewer";
  test.target = "viewer-test";
  pair.cmake.tests = {test};
  test.target = "test_viewer";
  pair.pure.tests = {test};
  CHECK(pair.differences().empty());
  pair.cmake.targets[2].groups[0].defines = {item("ONLY_HERE")};
  CHECK(pair.differences() == Words{"`viewer-test`: the CMake build defines `ONLY_HERE`, the mud.pure.toml build does not"});
}

TEST_CASE("pure: a test that has the name of its file is the program of the same files") {
  Pair pair;
  // `main = "tests/*.cpp"`: the test `size`, which add_executable(viewer-test-size) and add_test(test-size) make.
  for (const char* name : {"size", "list"}) {
    const std::string file = "tests/" + std::string(name) + ".cpp";
    pair.cmake.targets.push_back(target("viewer-test-" + std::string(name), Kind::program, {file}, group("CXX", "17")));
    pair.pure.targets.push_back(target("test_" + std::string(name), Kind::program, {file}, group("CXX", "17")));
    pair.pure.targets.back().from = pair.pure.targets[1].from;
    mud::BuildTest test;
    test.name = "test-" + std::string(name);
    test.target = pair.cmake.targets.back().name;
    pair.cmake.tests.push_back(test);
    test.name = name;
    test.target = pair.pure.targets.back().name;
    pair.pure.tests.push_back(test);
  }
  CHECK(pair.differences().empty());
  // Of other files it is another.
  pair.pure.targets.back().sources[0].path = "tests/other.cpp";
  CHECK(pair.differences().size() == 2);
}

TEST_CASE("pure: a test is no program in the count, however it is run") {
  Pair pair;
  mud::BuildTest test;
  test.name = "reads";
  test.target = "reads";
  test.args = {"a.txt"};
  pair.cmake.targets.push_back(target("reads", Kind::program, {"tests/reads.cpp"}, group("CXX", "17")));
  pair.cmake.tests = {test};
  pair.pure.targets.push_back(target("test_reads", Kind::program, {"tests/reads.cpp"}, group("CXX", "17")));
  pair.pure.targets[2].from = pair.pure.targets[1].from;
  test.target = "test_reads";
  pair.pure.tests = {test};
  auto result = mud::compare_builds(pair.cmake, pair.pure);
  CHECK(result.differences.empty());
  CHECK(result.programs == 1);
  CHECK(result.tests == 1);
  // The same program as a [[bin]] that a test starts is both, also when it is called like a test.
  pair.cmake.targets[2].output = pair.pure.targets[2].output = "test_reads";
  pair.pure.targets[2].name = pair.pure.tests[0].target = "bin_test_reads";
  result = mud::compare_builds(pair.cmake, pair.pure);
  CHECK(result.differences.empty());
  CHECK(result.programs == 2);
  CHECK(result.tests == 1);
}

TEST_CASE("pure: generated headers, by name and by what they say") {
  Pair pair;
  pair.cmake.headers["version.h"] = {"version.h", "/* made */\n#define V  \"1.2\"  // note\n"};
  pair.cmake.headers["late.h"] = {"late.h", std::nullopt};
  pair.pure.headers["version.h"] = {"gen/version.h", "#define V \"1.2\"\n"};
  CHECK(pair.differences() == Words{"the CMake build generates the header `late.h`, the mud.pure.toml build does not"});
  pair.pure.headers["late.h"] = {"late.h", "anything"};
  pair.pure.headers["version.h"].text = "#define V \"1.2.0\"\n";
  CHECK(pair.differences() == Words{"the generated header `version.h` differs: `#define V \"1.2\"` in the CMake build, `#define V \"1.2.0\"` in the mud.pure.toml build"});
  pair.cmake.headers["version.h"].text = "#ifdef foo_EXPORTS\n";
  pair.pure.headers["version.h"].text = "#ifdef bar_EXPORTS\n";
  CHECK(pair.differences().empty());
}

TEST_CASE("pure: tests by name, command and folder") {
  Pair pair;
  mud::BuildTest check;
  check.name = "Check";
  check.target = "viewer";
  check.args = {"--check", "<project>/a.png"};
  check.properties["WORKING_DIRECTORY"] = "<project>/data";
  pair.cmake.tests = {check};
  CHECK(pair.differences() == Words{"the test `Check` is only in the CMake build"});
  mud::BuildTest same = check;
  same.target = "bin_viewer";
  same.name = "other-name";
  pair.pure.tests = {same};
  CHECK(pair.differences().empty());
  pair.pure.tests[0].properties.clear();
  CHECK(pair.differences() == Words{"the test `Check` starts in `data/` in the CMake build, in the project's folder in the mud.pure.toml build"});
  pair.pure.tests[0].name = "check";
  pair.pure.tests[0].args = {"--check"};
  CHECK(pair.differences() == Words{"the test `Check` runs `viewer --check a.png` in the CMake build, `viewer --check` in the mud.pure.toml build"});
  // A file by its whole path or from where the test starts is one and the same.
  check.args = {"--in=<project>/data/a.png", "<project>"};
  pair.cmake.tests = {check};
  same.args = {"--in=a.png", ".."};
  same.properties["WORKING_DIRECTORY"] = "<project>/data";
  pair.pure.tests = {same};
  CHECK(pair.differences().empty());
  CHECK(mud::seen_from("<project>/a/b.txt <project-2>/c", "") == "a/b.txt <project-2>/c");
  // The cases of a test program are one test of it, whatever they are called.
  mud::BuildTest one;
  one.name = "Suite.One";
  one.target = "viewer";
  one.args = {"--gtest_filter=Suite.One"};
  mud::BuildTest whole;
  whole.name = "viewer";
  whole.target = "bin_viewer";
  pair.cmake.tests = {one};
  pair.pure.tests = {whole};
  CHECK(pair.differences().empty());
}

// --- The writer ---------------------------------------------------------------------------------

TEST_CASE("pure: sources as patterns where they fit") {
  const Words files = {"README.md",     "src/a.cpp",      "src/b.cpp",     "src/b.hpp",     "src/deep/c.cpp",
                       "src/deep/d/e.cpp", "src/main.cpp", "src/win.cpp",  "tests/a_test.cc", "tests/b_test.cc",
                       "tests/c_test.cc", "tests/util.cc"};
  const auto patterns = [&](const std::set<std::string>& wanted, const std::set<std::string>& beside = {}) {
    return mud::source_patterns(wanted, beside, files);
  };
  CHECK(patterns({"src/a.cpp"}) == Words{"src/a.cpp"});
  CHECK(patterns({"src/a.cpp", "src/b.cpp"}) == Words{"src/a.cpp", "src/b.cpp"});
  CHECK(patterns({"src/a.cpp", "src/b.cpp"}, {"src/main.cpp", "src/win.cpp"}) == Words{"src/*.cpp"});
  CHECK(patterns({"src/a.cpp", "src/b.cpp", "src/deep/c.cpp", "src/deep/d/e.cpp"}, {"src/main.cpp", "src/win.cpp"}) ==
        Words{"src/**/*.cpp"});
  CHECK(patterns({"src/a.cpp", "src/deep/c.cpp", "src/deep/d/e.cpp"}) == Words{"src/a.cpp", "src/deep/**/*.cpp"});
  CHECK(patterns({"tests/a_test.cc", "tests/b_test.cc", "tests/c_test.cc"}) == Words{"tests/*_test.cc"});
  // A few others can be left out, but no more than one for every four.
  const Words many = {"src/a.cc", "src/a.in.cc", "src/b.cc", "src/c.cc", "src/d.cc", "src/deep/x.cc", "src/e.cc"};
  const std::set<std::string> wanted = {"src/a.cc", "src/b.cc", "src/c.cc", "src/d.cc"};
  CHECK(mud::source_patterns(wanted, {"src/e.cc"}, many, true) == Words{"src/*.cc", "!src/a.in.cc"});
  CHECK(mud::source_patterns(wanted, {"src/e.cc"}, many).size() == 4);
  CHECK(mud::source_patterns(wanted, {}, many, true).size() == 4);
}

namespace {

// Writes the files of a project as it was configured on Linux.
struct Draft {
  mud::BuildDescription build;
  mud::PureInput input;

  explicit Draft(std::string_view script, Words files) {
    input.system = "linux";
    input.name = "viewer";
    input.version = "1.2.0";
    std::ranges::sort(files);
    input.files = std::move(files);
    input.commands = mud::read_script(script, "CMakeLists.txt");
  }
  mud::PureFiles write() {
    input.build = &build;
    return mud::write_pure(input);
  }
};

} // namespace

TEST_CASE("pure: a library, a program and a test, with what only other systems have") {
  Draft draft("add_library(image a.cpp)\n"                                // 1
              "target_compile_definitions(image PUBLIC MAX=64 PRIVATE INSIDE)\n" // 2
              "if(WIN32)\n"
              "  target_sources(image PRIVATE src/win.cpp)\n"             // 4
              "  target_link_libraries(image ws2_32)\n"                   // 5
              "else()\n"
              "  target_sources(image PRIVATE src/posix.cpp)\n"           // 7
              "endif()\n"
              "if(WIN32 AND ASIO)\n"
              "  target_compile_definitions(image PUBLIC ASIO_WIN)\n"     // 10
              "endif()\n",
              {"CMakeLists.txt", "app/viewer.cpp", "check/a.cpp", "include/image.h", "src/a.cpp", "src/b.cpp",
               "src/posix.cpp", "src/win.cpp"});
  auto& targets = draft.build.targets;
  targets.push_back(target("image", Kind::static_library, {"src/a.cpp", "src/b.cpp", "src/posix.cpp"}, group("CXX", "17")));
  targets[0].groups[0].defines = {item("MAX=64", 2), item("INSIDE", 2)};
  targets[0].groups[0].includes = {item("include"), item("src")};
  targets[0].interface_includes = {"include"};
  targets.push_back(target("image_test", Kind::program, {"check/a.cpp"}, group("CXX", "17")));
  targets.push_back(target("viewer", Kind::program, {"app/viewer.cpp"}, group("CXX", "17")));
  for (std::size_t i : {1U, 2U}) {
    targets[i].uses = {"image-id"};
    targets[i].groups[0].defines = {item("MAX=64", 9, "target_link_libraries")};
    targets[i].groups[0].includes = {item("include", 9, "target_link_libraries")};
  }
  targets[2].groups[0].defines.push_back(item("TITLE=\"a b\"", 9));
  mud::BuildTest plain;
  plain.name = "ImageTest";
  plain.target = "image_test";
  mud::BuildTest smoke;
  smoke.name = "smoke";
  smoke.target = "viewer";
  smoke.args = {"--check", "<project>/app/viewer.cpp"};
  draft.build.tests = {plain, smoke};
  draft.input.dependencies = "[dependencies]\nfmt = \"12\" # mine\n";
  draft.input.libraries = {{"doctest", "\"2.5\"", true}, {"zlib", "\"1.4\"", false}};

  const mud::PureFiles files = draft.write();
  CHECK(files.manifest.substr(files.manifest.find("[package]")) == R"([package]
name = "viewer"
version = "1.2.0"
cpp = 17

[lib]
sources = ["src/*.cpp"]
include = ["include"]
defines = ["MAX=64"]

[lib.unix]
sources = ["src/posix.cpp"]

[lib.windows]
# Read in CMakeLists.txt:4 and CMakeLists.txt:5: this system could not check it.
sources = ["src/win.cpp"]
links = ["ws2_32"]

[[bin]]
name = "viewer"
main = "app/viewer.cpp"
defines = ["TITLE=\"a b\""]

[[test]]
name = "imagetest"
main = "check/a.cpp"

[[test]]
name = "smoke"
script = ["{bin.viewer}", "--check", "app/viewer.cpp"]

[dependencies]
fmt = "12" # mine
zlib = "1.4"

[dev-dependencies]
doctest = "2.5"
)");
  CHECK(has(files.script, "target_compile_definitions(viewer PRIVATE \"INSIDE\")  # CMakeLists.txt:2\n"));
  CHECK_FALSE(has(files.script, "smoke"));
  CHECK(has(files.script, "# CMakeLists.txt:10, for windows:\n# target_compile_definitions(image PUBLIC ASIO_WIN)\n"));
  CHECK_FALSE(has(files.script, "image_test"));
  CHECK(files.library);
  CHECK(files.programs == 1);
  CHECK(files.tests == 2);
  for (const char* system : {"linux", "windows", "macos"}) {
    CAPTURE(system);
    CHECK(mud::parse_manifest(files.manifest, "mud.pure.toml").has_value());
  }
}

TEST_CASE("pure: include folders of one target, and src/ where <x.h> looks for it") {
  const auto manifest = [](const std::string& include) {
    Draft draft("", {"CMakeLists.txt", "app/viewer.cpp", "extern/stb.h", "include/image.h", "src/a.cpp",
                     "src/util/log.h", "tests/t.cpp", "tests/support/check.h"});
    draft.input.read = [&](const std::string& file) { return file == "src/a.cpp" ? include : ""; };
    auto& targets = draft.build.targets;
    targets.push_back(target("image", Kind::static_library, {"src/a.cpp"}, group("CXX", "17")));
    targets[0].groups[0].includes = {item("include"), item("src"), item("extern")};
    targets[0].interface_includes = {"include"};
    targets.push_back(target("viewer", Kind::program, {"app/viewer.cpp"}, group("CXX", "17")));
    targets[1].groups[0].includes = {item("app")};
    targets.push_back(target("t", Kind::program, {"tests/t.cpp"}, group("CXX", "17")));
    targets[2].groups[0].includes = {item("tests"), item("tests/support")};
    mud::BuildTest test;
    test.name = "t";
    test.target = "t";
    draft.build.tests = {test};
    const mud::PureFiles files = draft.write();
    CHECK_FALSE(has(files.script, "include_directories"));
    return files.manifest;
  };
  const std::string quoted = manifest("#include \"util/log.h\"\n#include <vector>\n");
  CAPTURE(quoted);
  CHECK(has(quoted, "private-include = [\"extern\"]\n"));
  CHECK(has(quoted, "main = \"app/viewer.cpp\"\ninclude = [\"app\"]\n"));
  CHECK(has(quoted, "main = \"tests/t.cpp\"\ninclude = [\"tests/support\"]\n"));
  CHECK(has(manifest("#  include <util/log.h>\n"), "private-include = [\"src\", \"extern\"]\n"));
}

TEST_CASE("pure: generated files") {
  Draft draft("configure_file(src/version.h.in version.h @ONLY)\n"
              "configure_file(tool.pc.in tool.pc)\n"
              "add_custom_command(OUTPUT parser.cpp\n  COMMAND gen)\n"
              "set(FLAVOUR sweet)\n",
              {"CMakeLists.txt", "main.cpp", "src/version.h.in", "tool.pc.in"});
  draft.input.read = [](const std::string& file) {
    return file == "src/version.h.in" ? std::string("@PROJECT_VERSION@ @FLAVOUR@ @MYSTERY@ ${NOT_THIS}") : std::string();
  };
  draft.build.cache = {{"CMAKE_PROJECT_NAME", "viewer"}, {"CMAKE_PROJECT_VERSION", "1.2"}};
  draft.build.targets.push_back(target("viewer", Kind::program, {"main.cpp"}, group("CXX", "17")));
  draft.build.targets[0].sources.push_back({"parser.cpp", true, 0, {}});
  draft.build.targets[0].groups[0].includes = {item("<build>")};
  draft.build.headers["version.h"] = {"version.h", "x"};
  const std::string script = draft.write().script;
  CHECK(has(script, "set(PROJECT_VERSION \"1.2\")\nset(FLAVOUR \"sweet\")\n# set(MYSTERY ...)"));
  CHECK(has(script, "configure_file(\"${MUD_PROJECT_DIR}/src/version.h.in\" \"${CMAKE_CURRENT_BINARY_DIR}/version.h\" @ONLY)"));
  CHECK(has(script, "target_include_directories(bin_viewer PRIVATE \"${CMAKE_CURRENT_BINARY_DIR}\")"));
  CHECK(has(script, "# parser.cpp, compiled into bin_viewer: make it here"));
  CHECK(has(script, "# CMakeLists.txt:3:\n# add_custom_command(OUTPUT parser.cpp\n#   COMMAND gen)\n"));
  CHECK(has(script, "# configure_file(tool.pc.in tool.pc)"));
  CHECK_FALSE(has(script, "NOT_THIS"));
}

TEST_CASE("pure: a template that mud fills in by itself") {
  const auto drafted = [](const std::string& version, const std::string& text, const std::string& made,
                          const std::string& include = "\"version.h\"") {
    Draft draft("configure_file(src/version.h.in version.h)\n", {"CMakeLists.txt", "app/main.cpp", "src/version.h.in"});
    draft.input.version = version;
    draft.input.read = [&](const std::string& file) {
      return file == "src/version.h.in" ? text : "#include " + include + "\nint main() {}\n";
    };
    draft.input.read_built = [&](const std::string& file) { return file == "version.h" ? made : std::string(); };
    draft.build.targets.push_back(target("viewer", Kind::program, {"app/main.cpp"}, group("CXX", "17")));
    draft.build.targets[0].groups[0].includes = {item("<build>")};
    draft.build.headers["version.h"] = {"version.h", made};
    return draft.write().script;
  };
  CHECK(drafted("1.2.0", "V \"@PROJECT_VERSION@\"\n", "V \"1.2.0\"\n").empty());
  CHECK(drafted("1.2.0", "@PROJECT_VERSION_MAJOR@ @GIT_COMMIT@ @CMAKE_CXX_COMPILER_ID@.\n", "1 0123abcd GNU.\n").empty());
  // Another value, a name of the project's own, a check, or an #include that would not find it.
  CHECK(has(drafted("1.2.0", "V \"@PROJECT_VERSION@\"\n", "V \"1.2\"\n"), "configure_file("));
  CHECK(has(drafted("1.2.0", "@PROJECT_VERSION@ @MINE@\n", "1.2.0 x\n"), "configure_file("));
  CHECK(has(drafted("1.2.0", "#cmakedefine A\n@PROJECT_VERSION@\n", "1.2.0\n"), "configure_file("));
  CHECK(has(drafted("1.2.0", "@GIT_COMMIT@\n", "dirty\n"), "configure_file("));
  CHECK(has(drafted("1.2.0", "@PROJECT_VERSION@\n", "1.2.0\n", "<version.h>"), "configure_file("));
}

TEST_CASE("pure: how tests are run") {
  Draft draft("", {"CMakeLists.txt", "app/tool.cpp", "data/a.txt", "spec.py", "tests/one.cpp", "tests/three.cpp",
                   "tests/two.cpp", "tests/words.cpp", "tools/check.sh"});
  auto& targets = draft.build.targets;
  for (const char* name : {"one", "three", "two", "words"}) {
    targets.push_back(target(name, Kind::program, {"tests/" + std::string(name) + ".cpp"}, group("CXX", "17")));
  }
  targets.push_back(target("tool", Kind::program, {"app/tool.cpp"}, group("CXX", "17")));
  const auto test = [&](const std::string& name, const std::string& program, const Words& args, const std::string& folder = "") {
    mud::BuildTest one;
    one.name = name;
    one.target = program;
    one.args = args;
    if (!folder.empty()) one.properties["WORKING_DIRECTORY"] = folder;
    draft.build.tests.push_back(one);
  };
  for (const char* name : {"one", "two", "three"}) test(name, name, {}, "<build>");
  test("words", "words", {"<project>/data/a.txt"}, "<project>/data");
  test("Spec", "", {"/usr/bin/python3.12", "<project>/spec.py", "--in=<project>/data/a.txt", "<build>/x/tool --fast"});
  test("shell", "", {"<project>/tools/check.sh", "<project>"}, "<project>/tools");
  test("built", "", {"<build>/gen/other"});
  test("here", "tool", {"out/file.txt"}); // from the build folder, which mud does not start it in
  draft.build.tests.back().properties["TIMEOUT"] = "5";
  draft.build.tests[4].properties["ENVIRONMENT"] = "A=1";
  const mud::PureFiles files = draft.write();
  CHECK(files.manifest.substr(files.manifest.find("[[test]]")) == R"([[test]]
main = "tests/*.cpp"

[[test]]
name = "words"
main = "tests/words.cpp"
args = ["a.txt"]
folder = "data"

[[test]]
name = "spec"
script = ["python3", "spec.py", "--in=data/a.txt", "{bin.tool} --fast"]

[[test]]
name = "shell"
script = ["tools/check.sh", ".."]
folder = "tools"
)");
  CHECK(has(files.script, "add_test(NAME built COMMAND"));
  CHECK(has(files.script, "add_test(NAME here COMMAND bin_tool \"out/file.txt\")"));
  CHECK(has(files.script, "set_tests_properties(here PROPERTIES TIMEOUT \"5\")"));
  CHECK(has(files.script, "set_tests_properties(spec PROPERTIES ENVIRONMENT \"A=1\")"));
  CHECK_FALSE(has(files.script, "WORKING_DIRECTORY"));
}

TEST_CASE("pure: settings of all targets, of one and of one file") {
  Draft draft("add_compile_options(-fno-rtti)\n"
              "if(HAVE_POLL)\n  add_compile_definitions(USE_POLL)\nendif()\n"
              "if(NOT MSVC)\n  if(HAVE_PPOLL)\n    add_compile_definitions(USE_PPOLL)\n  endif()\nendif()\n"
              "add_compile_options($<$<CONFIG:Debug>:-DCHECKS>)\n"
              "set(CMAKE_CXX_VISIBILITY_PRESET hidden)\n",
              {"CMakeLists.txt", "a.cpp", "b.cpp", "b_fast.cpp", "src/time.h"});
  auto& targets = draft.build.targets;
  targets.push_back(target("a", Kind::program, {"a.cpp"}, group("CXX", "17")));
  targets.push_back(target("b", Kind::program, {"b.cpp", "b_fast.cpp"}, group("CXX", "14")));
  for (mud::BuildTarget& each : targets) {
    each.groups[0].flags = {item("-fno-rtti", 1, "add_compile_options"), {"-fvisibility=hidden", {}}};
    each.groups[0].defines = {item("USE_POLL", 3), item("USE_PPOLL", 7), item("CHECKS", 10)};
  }
  targets[1].groups.push_back(targets[1].groups[0]);
  targets[1].groups[1].flags.push_back(item("-mavx2", 12, "set_source_files_properties"));
  targets[1].sources[1].group = 1;
  draft.input.read = [](const std::string& file) { return file == "b_fast.cpp" ? "int f();" : "int main() {}"; };
  const mud::PureFiles files = draft.write();
  CHECK(has(files.manifest, "[build]\ndefines = [\"USE_POLL\"]\n"));
  CHECK(has(files.manifest, "[build.linux]\n# CMakeLists.txt:7, in if(HAVE_PPOLL): it holds here, the other systems may differ.\ndefines = [\"USE_PPOLL\"]\n"));
  CHECK(has(files.manifest, "[build.unix]\nflags = [\"-fno-rtti\"]\n"));
  CHECK(has(files.manifest, "options = { CMAKE_CXX_VISIBILITY_PRESET = \"hidden\" }"));
  CHECK(has(files.manifest, "name = \"b\"\nmain = \"b.cpp\"\nsources = [\"b_fast.cpp\"]\n"));
  CHECK(has(files.script, "  target_compile_definitions(${target} PRIVATE \"$<$<CONFIG:Debug>:CHECKS>\")"));
  CHECK(has(files.script, "  set_property(SOURCE \"${MUD_PROJECT_DIR}/b_fast.cpp\"\n    APPEND PROPERTY COMPILE_OPTIONS \"-mavx2\")"));
  CHECK(has(files.script, "set_target_properties(bin_b PROPERTIES CXX_STANDARD 14)"));
  // Only Visual C++ looks in src/ for <time.h>.
  CHECK_FALSE(has(files.script, "src/time.h"));
  draft.input.system = "windows";
  CHECK(has(draft.write().script, "# src/time.h would take the place of the system's <time.h>"));
}

TEST_CASE("pure: a library of headers alone") {
  Draft draft("target_compile_definitions(tiny INTERFACE TINY_HEADER_ONLY)\n", {"include/tiny.h", "one.cpp"});
  mud::BuildTarget tiny = target("tiny", Kind::interface, {}, {});
  tiny.groups.clear();
  tiny.interface_includes = {"include"};
  draft.build.targets = {tiny, target("one", Kind::program, {"one.cpp"}, group("CXX", "17"))};
  draft.build.targets[1].uses = {"tiny-id"};
  draft.build.targets[1].groups[0].defines = {item("TINY_HEADER_ONLY", 9, "target_link_libraries")};
  draft.build.targets[1].groups[0].includes = {item("include", 9, "target_link_libraries")};
  const mud::PureFiles files = draft.write();
  CHECK(has(files.manifest, "[lib]\nsources = []\ninclude = [\"include\"]\ndefines = [\"TINY_HEADER_ONLY\"]\n\n[[bin]]"));
  CHECK(files.script.empty());
}

TEST_CASE("pure: names that mud.toml does not take, and programs of the same name") {
  Draft draft("", {"a.c", "b.c"});
  draft.build.targets.push_back(target("SimpleNES", Kind::program, {"a.c"}, group("C", "")));
  draft.build.targets.push_back(target("simplenes", Kind::program, {"b.c"}, group("C", "")));
  draft.build.targets[0].groups[0].named_standard = false;
  draft.build.targets[1].groups[0].named_standard = false;
  const mud::PureFiles files = draft.write();
  CHECK(has(files.manifest, "name = \"SimpleNES\""));
  CHECK(has(files.manifest, "name = \"simplenes-2\""));
  CHECK_FALSE(has(files.manifest, "cpp ="));
  CHECK(has(files.script, "# The program `simplenes` is `simplenes-2` here"));
}

TEST_CASE("pure: the tables of dependencies of a mud.toml") {
  CHECK(mud::dependency_tables("[package]\nname = \"a\"\n\n[dependencies]\nfmt = \"12\" # here\n\n"
                               "[cmake]\nroot = \"CMakeLists.txt\"\nfrom-machine = [\n  \"*\",\n]\n\n"
                               "[dependencies.curl]\ntargets = [\n  \"CURL::libcurl\",\n]\n\n"
                               "[dependencies.curl.windows]\noptions = { A = false }\n\n[[bin]]\nname = \"x\"\n"
                               "[dev-dependencies]\ndoctest = \"2\"\n[overrides]\nzlib = \"1\"\n") ==
        "[dependencies]\nfmt = \"12\" # here\n\n[dependencies.curl]\ntargets = [\n  \"CURL::libcurl\",\n]\n\n"
        "[dependencies.curl.windows]\noptions = { A = false }\n\n[dev-dependencies]\ndoctest = \"2\"\n"
        "[overrides]\nzlib = \"1\"\n");
  CHECK(mud::dependency_tables("[package]\nname = \"a\"\n").empty());
}

TEST_CASE("pure: what an older CMake does not report is read from the CMake files") {
  mud::BuildDescription build;
  build.targets.push_back(target("image", Kind::static_library, {"src/a.cpp"}, group("CXX", "17")));
  build.targets.push_back(target("viewer", Kind::program, {"app/viewer.cpp"}, group("CXX", "17")));
  mud::complete_description(
      build, mud::read_script("target_link_libraries(viewer PRIVATE image ZLIB::ZLIB m ${MORE})\n"
                              "target_include_directories(image PUBLIC include $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>\n"
                              "  ${CMAKE_CURRENT_BINARY_DIR}/gen $<INSTALL_INTERFACE:include> PRIVATE src)\n",
                              "lib/CMakeLists.txt"));
  REQUIRE(build.targets[1].links.size() == 2);
  CHECK(build.targets[1].links[0].text == "ZLIB::ZLIB");
  CHECK(build.targets[1].links[1].text == "m");
  REQUIRE(build.imported.size() == 1);
  CHECK(build.targets[0].interface_includes == Words{"lib/include", "lib", "<build>/lib/gen"});
}

TEST_CASE("pure: a program with windows, and its name") {
  Draft draft("add_executable(SimpleNES WIN32 MACOSX_BUNDLE main.cpp)\n"
              "add_executable(tool WIN32 tool.cpp)\n",
              {"main.cpp", "tool.cpp"});
  draft.build.targets = {target("SimpleNES", Kind::program, {"main.cpp"}, group("CXX", "17")),
                         target("tool", Kind::program, {"tool.cpp"}, group("CXX", "17"))};
  const mud::PureFiles files = draft.write();
  CAPTURE(files.manifest);
  CAPTURE(files.script);
  CHECK(has(files.manifest, "name = \"SimpleNES\"\nmain = \"main.cpp\"\ngui = true\n"));
  CHECK(has(files.script, "set_target_properties(bin_tool PROPERTIES WIN32_EXECUTABLE ON)"));
  CHECK_FALSE(has(files.script, "bin_SimpleNES"));
}
