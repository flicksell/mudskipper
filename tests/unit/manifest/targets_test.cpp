// [lib], [[bin]], [[test]], [cmake], the path rules and the reserved keys.
#include "doctest/doctest.h"

#include <string>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

using Strings = std::vector<std::string>;

// A manifest whose [lib].include holds one path, written on line 5.
std::string with_path(const std::string& path) {
  return package + "[lib]\ninclude = ['" + path + "']\n";
}

} // namespace

TEST_CASE("manifest: [lib] with every key") {
  const mud::Manifest m = parse_ok(package + R"(
[lib]
type = "shared"
sources = ["src/**/*.cpp", "extra/*.c"]
include = ["include", "third_party/include"]
defines = ["GAME_API=1", "GAME_SHARED"]
)");
  REQUIRE(m.lib.has_value());
  CHECK(m.lib->type == mud::LibType::shared_lib);
  CHECK(m.lib->sources == Strings{"src/**/*.cpp", "extra/*.c"});
  CHECK(m.lib->include == Strings{"include", "third_party/include"});
  CHECK(m.lib->defines == Strings{"GAME_API=1", "GAME_SHARED"});
}

TEST_CASE("manifest: an empty [lib] is present with nothing set") {
  const mud::Manifest m = parse_ok(package + "[lib]\n");
  REQUIRE(m.lib.has_value());
  CHECK_FALSE(m.lib->type.has_value());
  CHECK_FALSE(m.lib->sources.has_value());
  CHECK_FALSE(m.lib->include.has_value());
  CHECK(m.lib->defines.empty());
}

TEST_CASE("manifest: an empty list in [lib] is set, which differs from absent") {
  const mud::Manifest m = parse_ok(package + "[lib]\nsources = []\ninclude = []\n");
  REQUIRE(m.lib.has_value());
  REQUIRE(m.lib->sources.has_value());
  CHECK(m.lib->sources->empty());
  REQUIRE(m.lib->include.has_value());
  CHECK(m.lib->include->empty());
}

TEST_CASE("manifest: library types") {
  CHECK(parse_ok(package + "[lib]\ntype = \"static\"\n").lib->type == mud::LibType::static_lib);
  CHECK(parse_ok(package + "[lib]\ntype = \"shared\"\n").lib->type == mud::LibType::shared_lib);
  CHECK(parse_ok(package + "[lib]\ntype = \"header-only\"\n").lib->type ==
        mud::LibType::header_only);
  CHECK(message(package + "[lib]\ntype = \"dynamic\"\n") ==
        "mud.toml:5: `lib.type` must be one of \"static\", \"shared\", \"header-only\", found "
        "\"dynamic\"");
  CHECK(message(package + "[lib]\ntype = 1\n") ==
        "mud.toml:5: `lib.type` must be a string, found an integer");
}

TEST_CASE("manifest: [lib] type errors") {
  CHECK(message(package + "[lib]\nsources = \"src/*.cpp\"\n") ==
        "mud.toml:5: `lib.sources` must be an array of strings, found a string");
  CHECK(message(package + "[lib]\ninclude = [true]\n") ==
        "mud.toml:5: `lib.include` must be an array of strings, found a boolean");
  CHECK(message(package + "[lib]\ndefines = 1\n") ==
        "mud.toml:5: `lib.defines` must be an array of strings, found an integer");
  CHECK(has(message(package + "[lib]\ndefines = [\"9LIVES\"]\n"),
            "mud.toml:5: `lib.defines` has an invalid definition: `9LIVES`"));
}

TEST_CASE("manifest: paths are relative, use '/' and stay inside the project") {
  CHECK(message(with_path("/usr/include")) ==
        "mud.toml:5: `lib.include` must be relative to the project: `/usr/include`");
  CHECK(message(with_path("C:/sdk/include")) ==
        "mud.toml:5: `lib.include` must be relative to the project: `C:/sdk/include`");
  CHECK(message(with_path("include\\game")) ==
        "mud.toml:5: `lib.include` must use `/` as the separator: `include\\game`");
  CHECK(message(with_path("C:\\sdk")) ==
        "mud.toml:5: `lib.include` must use `/` as the separator: `C:\\sdk`");
  CHECK(message(with_path("..")) == "mud.toml:5: `lib.include` must stay inside the project: `..`");
  CHECK(message(with_path("../include")) ==
        "mud.toml:5: `lib.include` must stay inside the project: `../include`");
  CHECK(message(with_path("src/../../include")) ==
        "mud.toml:5: `lib.include` must stay inside the project: `src/../../include`");
  CHECK(message(with_path("./../include")) ==
        "mud.toml:5: `lib.include` must stay inside the project: `./../include`");
  CHECK(message(with_path("")) == "mud.toml:5: `lib.include` must not be empty");
}

TEST_CASE("manifest: paths are stored without '.', '..' and doubled or trailing slashes") {
  const auto stored = [](const std::string& path) {
    return parse_ok(with_path(path)).lib->include->front();
  };
  CHECK(stored("include") == "include");
  CHECK(stored("./include") == "include");
  CHECK(stored("include/") == "include");
  CHECK(stored("src//game") == "src/game");
  CHECK(stored("src/../include") == "include");
  CHECK(stored("a/b/../../c/./d") == "c/d");
  CHECK(stored("a/..b/c") == "a/..b/c");
  CHECK(stored(".") == ".");
  CHECK(stored("src/..") == ".");
}

TEST_CASE("manifest: the path rules apply to every path and glob") {
  CHECK(message(package + "[lib]\nsources = [\"src/*.cpp\",\n  \"../other/*.cpp\"]\n") ==
        "mud.toml:6: `lib.sources` must stay inside the project: `../other/*.cpp`");
  CHECK(message(package + "[[bin]]\nname = \"tool\"\nmain = \"/tmp/tool.cpp\"\n") ==
        "mud.toml:6: `bin.main` must be relative to the project: `/tmp/tool.cpp`");
  CHECK(message(package +
                "[[bin]]\nname = \"tool\"\nmain = \"tool.cpp\"\nsources = ['tools\\*.cpp']\n") ==
        "mud.toml:7: `bin.sources` must use `/` as the separator: `tools\\*.cpp`");
  CHECK(message(package + "[[test]]\nname = \"t\"\nmain = \"../t.cpp\"\n") ==
        "mud.toml:6: `test.main` must stay inside the project: `../t.cpp`");
  CHECK(message(package + "[[test]]\nname = \"t\"\nmain = \"t.cpp\"\nsources = [\"\"]\n") ==
        "mud.toml:7: `test.sources` must not be empty");
  CHECK(message(package + "[cmake]\nscript = \"../build.cmake\"\n") ==
        "mud.toml:5: `cmake.script` must stay inside the project: `../build.cmake`");

  const mud::Manifest m = parse_ok(package + R"(
[lib]
sources = ["./src/**/*.cpp"]
[[bin]]
name = "tool"
main = "./tools/../src/tool.cpp"
sources = ["tools//*.cpp"]
[cmake]
script = "./cmake/extra.cmake"
)");
  CHECK(m.lib->sources == Strings{"src/**/*.cpp"});
  CHECK(m.bins[0].main == "src/tool.cpp");
  CHECK(m.bins[0].sources == Strings{"tools/*.cpp"});
  CHECK(m.script == "cmake/extra.cmake");
}

TEST_CASE("manifest: [[bin]] tables are kept in manifest order") {
  const mud::Manifest m = parse_ok(package + R"(
[[bin]]
name = "zebra"
main = "src/zebra.cpp"
sources = ["tools/*.cpp", "shared/**/*.cc"]

[[bin]]
name = "apple"
main = "src/apple.cpp"
)");
  REQUIRE(m.bins.size() == 2);
  CHECK(m.bins[0].name == "zebra");
  CHECK(m.bins[0].main == "src/zebra.cpp");
  CHECK(m.bins[0].sources == Strings{"tools/*.cpp", "shared/**/*.cc"});
  CHECK(m.bins[1].name == "apple");
  CHECK(m.bins[1].main == "src/apple.cpp");
  CHECK(m.bins[1].sources.empty());
  CHECK(m.tests.empty());
}

TEST_CASE("manifest: [[test]] tables take the same keys as [[bin]]") {
  const mud::Manifest m = parse_ok(package + R"(
[[test]]
name = "parse"
main = "tests/parse.cpp"

[[test]]
name = "eval"
main = "tests/eval.cpp"
sources = ["tests/support/*.cpp"]
)");
  REQUIRE(m.tests.size() == 2);
  CHECK(m.tests[0].name == "parse");
  CHECK(m.tests[0].main == "tests/parse.cpp");
  CHECK(m.tests[1].name == "eval");
  CHECK(m.tests[1].sources == Strings{"tests/support/*.cpp"});
  CHECK(m.bins.empty());
}

TEST_CASE("manifest: an inline array of tables works like [[bin]]") {
  const mud::Manifest m = parse_ok("bin = [{ name = \"a\", main = \"a.cpp\" }]\n" + package);
  REQUIRE(m.bins.size() == 1);
  CHECK(m.bins[0].name == "a");
}

TEST_CASE("manifest: an empty `bin` or `test` array is an error") {
  mud::Error error = parse_error("bin = []\n" + package);
  CHECK(error.message == "mud.toml:1: `bin` must be an array of tables, found an empty array");
  CHECK(error.help == "write each executable as a [[bin]] table, or leave `bin` out");
  error = parse_error("test = []\n" + package);
  CHECK(error.message == "mud.toml:1: `test` must be an array of tables, found an empty array");
  CHECK(error.help == "write each test as a [[test]] table, or leave `test` out");
}

TEST_CASE("manifest: a path containing `$<` is an error") {
  CHECK(message(package + "[lib]\ninclude = [\"inc$<1:x>\"]\n") ==
        "mud.toml:5: `lib.include` contains `$<`, which CMake would read as a generator "
        "expression: `inc$<1:x>`");
  CHECK(message(package + "[cmake]\nscript = \"a$<b.cmake\"\n").find("contains `$<`") !=
        std::string::npos);
}

TEST_CASE("manifest: [[bin]] and [[test]] need a name and a main") {
  CHECK(message(package + "[[bin]]\nmain = \"src/tool.cpp\"\n") ==
        "mud.toml:4: missing required key `bin.name`");
  CHECK(message(package + "[[bin]]\nname = \"tool\"\n") ==
        "mud.toml:4: missing required key `bin.main`");
  CHECK(message(package + "[[test]]\nmain = \"tests/t.cpp\"\n") ==
        "mud.toml:4: missing required key `test.name`");
  CHECK(message(package + "[[test]]\nname = \"t\"\n") ==
        "mud.toml:4: missing required key `test.main`");
  // The line is that of the table at fault, not of the first one.
  CHECK(message(package + "[[bin]]\nname = \"a\"\nmain = \"a.cpp\"\n[[bin]]\nname = \"b\"\n") ==
        "mud.toml:7: missing required key `bin.main`");
}

TEST_CASE("manifest: [[bin]] and [[test]] names may have capitals, and are else as a package's") {
  for (const char* name : {"", "_tool", "2nd", "my tool", "a.b"}) {
    CAPTURE(name);
    const std::string body = std::string("name = \"") + name + "\"\nmain = \"main.cpp\"\n";
    CHECK(has(message(package + "[[bin]]\n" + body), "mud.toml:5: `bin.name` is not a valid name"));
    CHECK(
        has(message(package + "[[test]]\n" + body), "mud.toml:5: `test.name` is not a valid name"));
  }
  CHECK(parse_ok(package + "[[bin]]\nname = \"my-tool_2\"\nmain = \"m.cpp\"\n").bins[0].name ==
        "my-tool_2");
  CHECK(parse_ok(package + "[[bin]]\nname = \"SimpleNES\"\nmain = \"m.cpp\"\n").bins[0].name ==
        "SimpleNES");
  CHECK(has(message("[package]\nname = \"Game\"\nversion = \"0.1.0\"\n"), "is not a valid name"));
}

TEST_CASE("manifest: [[bin]] files and gui") {
  const std::string bin = package + "[[bin]]\nname = \"a\"\nmain = \"a.cpp\"\n";
  const auto one = [&](const std::string& rest, std::string_view system) {
    auto read = mud::parse_manifest(bin + rest, "mud.toml", system);
    REQUIRE(read.has_value());
    return read->bins[0];
  };
  using Lines = std::vector<std::string>;
  const std::string all = "files = [\"./assets/\", \"data/keys.conf\"]\ngui = true\n"
                          "[bin.macos]\nfiles = [\"a.icns\"]\n[bin.unix]\nfiles = [\"u\"]\n";
  CHECK(one(all, "linux").files == Lines{"assets", "data/keys.conf", "u"});
  CHECK(one(all, "linux").other_files == Lines{"a.icns"});
  CHECK(one(all, "macos").files == Lines{"assets", "data/keys.conf", "u", "a.icns"});
  CHECK(one(all, "windows").files == Lines{"assets", "data/keys.conf"});
  CHECK(one(all, "windows").gui);
  CHECK_FALSE(one("", "windows").gui);

  CHECK(message(bin + "files = [\"a/*.png\"]\n") == "mud.toml:7: `bin.files` takes no pattern: `a/*.png`");
  CHECK(message(bin + "files = [\".\"]\n") == "mud.toml:7: `bin.files` names the whole project");
  CHECK(has(message(bin + "files = [\"../x\"]\n"), "must stay inside the project"));
  CHECK(has(message(bin + "gui = \"yes\"\n"), "`bin.gui` must be a boolean"));
  // A program has them, and the same on every system but for `files`.
  const std::string test = package + "[[test]]\nname = \"a\"\nmain = \"a.cpp\"\n";
  CHECK(message(test + "files = [\"x\"]\n") == "mud.toml:7: unknown key `files` in [[test]]");
  CHECK(message(test + "[test.windows]\nfiles = [\"x\"]\n") ==
        "mud.toml:8: unknown key `files` in [test.windows]");
  CHECK(message(bin + "[bin.windows]\ngui = true\n") == "mud.toml:8: unknown key `gui` in [bin.windows]");
}

TEST_CASE("manifest: [[bin]] and [[test]] type errors") {
  mud::Error error = parse_error(package + "[bin]\nname = \"tool\"\nmain = \"src/tool.cpp\"\n");
  CHECK(error.message == "mud.toml:4: `bin` must be an array of tables, found a table");
  CHECK(error.help == "write it as [[bin]]");

  error = parse_error(package + "[test]\nname = \"t\"\n");
  CHECK(error.message == "mud.toml:4: `test` must be an array of tables, found a table");
  CHECK(error.help == "write it as [[test]]");

  CHECK(message("bin = \"tool\"\n" + package) ==
        "mud.toml:1: `bin` must be an array of tables, found a string");
  CHECK(message("test = [1, 2]\n" + package) ==
        "mud.toml:1: `test` must be an array of tables, found an array");
  CHECK(message(package + "[[bin]]\nname = 1\nmain = \"m.cpp\"\n") ==
        "mud.toml:5: `bin.name` must be a string, found an integer");
  CHECK(message(package + "[[bin]]\nname = \"a\"\nmain = [\"m.cpp\"]\n") ==
        "mud.toml:6: `bin.main` must be a string, found an array");
  CHECK(message(package + "[[test]]\nname = \"a\"\nmain = \"m.cpp\"\nsources = \"x.cpp\"\n") ==
        "mud.toml:7: `test.sources` must be an array of strings, found a string");
}

TEST_CASE("manifest: [cmake] options and script") {
  const mud::Manifest m = parse_ok(package + R"(
[cmake]
options = { MYAPP_GPU = true, MYAPP_BACKEND = "vulkan", MYAPP_JOBS = 8, MYAPP_OFF = false }
script = "cmake/extra.cmake"
)");
  REQUIRE(m.cmake_options.size() == 4);
  CHECK(m.cmake_options.at("MYAPP_GPU") == mud::OptionValue(true));
  CHECK(m.cmake_options.at("MYAPP_OFF") == mud::OptionValue(false));
  CHECK(m.cmake_options.at("MYAPP_BACKEND") == mud::OptionValue(std::string("vulkan")));
  CHECK(m.cmake_options.at("MYAPP_JOBS") == mud::OptionValue(std::int64_t{8}));
  CHECK(m.script == "cmake/extra.cmake");

  // The script is set only when the manifest gives it.
  CHECK_FALSE(parse_ok(package + "[cmake]\n").script.has_value());
  CHECK(parse_ok(package + "[cmake.options]\nA = 1\n").cmake_options.at("A") ==
        mud::OptionValue(std::int64_t{1}));
}

TEST_CASE("manifest: [cmake] errors") {
  CHECK(
      message(package + "[cmake]\noptions = { RATIO = 1.5 }\n") ==
      "mud.toml:5: `cmake.options.RATIO` must be a string, a boolean or an integer, found a float");
  CHECK(
      message(package + "[cmake]\noptions = { LIST = [1] }\n") ==
      "mud.toml:5: `cmake.options.LIST` must be a string, a boolean or an integer, found an array");
  CHECK(message(package + "[cmake]\noptions = [\"A=1\"]\n") ==
        "mud.toml:5: `cmake.options` must be a table, found an array");
  CHECK(message(package + "[cmake]\nscript = true\n") ==
        "mud.toml:5: `cmake.script` must be a string, found a boolean");
  CHECK(message(package + "[cmake]\nscript = \"\"\n") ==
        "mud.toml:5: `cmake.script` must not be empty");
}

TEST_CASE("manifest: [cmake].options key pattern") {
  for (const char* name : {"A", "a", "_", "_private", "MY_OPT", "my-opt", "my.opt", "A0_b.c-9"}) {
    CAPTURE(name);
    const mud::Manifest m =
        parse_ok(package + "[cmake]\noptions = { \"" + name + "\" = true }\n");
    CHECK(m.cmake_options.at(name) == mud::OptionValue(true));
  }
  for (const char* name :
       {"", "1A", ".A", "-A", "A=B", "A B", "A+B", "A:B", "A$B", "A*B", "A?B", "A[0]", "A/B",
        "A;B"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(package + "[cmake]\noptions = { \"" + name + "\" = 1 }\n");
    CHECK(error.message ==
          std::string("mud.toml:5: invalid option name `") + name + "` in [cmake.options]");
    CHECK(has(error.help, "letter or `_`"));
  }
  // Exact line in a [cmake.options] table, and newlines inside a quoted key stay single-line.
  CHECK(message(package + "[cmake.options]\nOK = 1\n\"BAD=KEY\" = 2\n") ==
        "mud.toml:6: invalid option name `BAD=KEY` in [cmake.options]");
  CHECK(has(parse_error(package + "[cmake.options]\n\"A\\nB\" = 1\n").message,
            "mud.toml:5: invalid option name "));
}

TEST_CASE("manifest: reserved keys and tables are rejected as not supported yet") {
  CHECK(message(package + "[profile.release]\nopt-level = 3\n") ==
        "mud.toml:4: [profile] is not supported yet");
  CHECK(message(package + "[profile.dev]\n\n[profile.release]\n") ==
        "mud.toml:4: [profile] is not supported yet");
}

TEST_CASE("manifest: [cmake] root and conventions (wrapped.md)") {
  const mud::Manifest plain = parse_ok(package + "[cmake]\nroot = \"CMakeLists.txt\"\n");
  CHECK(plain.root == "CMakeLists.txt");
  CHECK_FALSE(plain.conventions);
  const mud::Manifest sub =
      parse_ok(package + "[cmake]\nroot = \"./cpp/CMakeLists.txt\"\nconventions = true\n");
  CHECK(sub.root == "cpp/CMakeLists.txt");
  CHECK(sub.conventions);

  CHECK(message(package + "[cmake]\nroot = \"cmake/project.cmake\"\n") ==
        "mud.toml:5: `cmake.root` must name a file called CMakeLists.txt: `cmake/project.cmake`");
  CHECK(message(package + "[cmake]\nroot = \"../CMakeLists.txt\"\n").starts_with(
      "mud.toml:5: `cmake.root` "));
  CHECK(message(package + "[cmake]\nconventions = true\n") ==
        "mud.toml:5: `cmake.conventions` needs `cmake.root`");
  CHECK(message(package + "[cmake]\nroot = \"CMakeLists.txt\"\nconventions = \"yes\"\n") ==
        "mud.toml:6: `cmake.conventions` must be a boolean, found a string");
}

TEST_CASE("manifest: reserved [cmake].options names are rejected") {
  for (const char* name :
       {"CMAKE_INSTALL_PREFIX", "CMAKE_TOOLCHAIN_FILE", "CMAKE_BUILD_TYPE", "CMAKE_PREFIX_PATH",
        "CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_MAKE_PROGRAM", "MUD_HOOK_DIR",
        "FETCHCONTENT_SOURCE_DIR_IMGUI", "CMAKE_PROJECT_INCLUDE", "CMAKE_PROJECT_INCLUDE_BEFORE",
        "MUD_PROFILE"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(package + "[cmake]\noptions = { " + std::string(name) + " = \"x\" }\n");
    CHECK(has(error.message, std::string("mud.toml:5: `cmake.options.") + name + "` is reserved"));
    CHECK_FALSE(error.help.empty());
  }
}

TEST_CASE("manifest: an option the generated build would hide is an error in native mode") {
  const std::string options = "[cmake]\noptions = { CMAKE_CXX_EXTENSIONS = true }\n";
  const mud::Error error = parse_error(package + options);
  CHECK(error.message == "mud.toml:5: `cmake.options.CMAKE_CXX_EXTENSIONS` would have no effect: "
                         "the build mud generates sets this variable itself");
  CHECK(error.help.find("CXX_EXTENSIONS <value>") != std::string::npos);
  CHECK(parse_error(package + "[cmake]\noptions = { CMAKE_CXX_STANDARD = 23 }\n").help ==
        "set `cpp` in [package]");
  // A project's own CMakeLists.txt reads what it is given.
  CHECK(parse_ok(package + options + "root = \"CMakeLists.txt\"\n").cmake_options.size() == 1);
  // Without `c`, the generated build leaves C's standard alone.
  CHECK(parse_ok(package + "[cmake]\noptions = { CMAKE_C_STANDARD = 11 }\n").cmake_options.size() ==
        1);
}

TEST_CASE("manifest: a definition no compiler could be given is an error") {
  CHECK(parse_error(package + "[build]\ndefines = ['A=C:\\']\n").message ==
        "mud.toml:5: `build.defines` has a definition that ends in `\\`, which the compiler would "
        "read as a line that goes on: `A=C:\\`");
  CHECK(parse_error(package + "[lib]\ndefines = ['A=\"$(HOME)\"']\n").message.find("`$(...)`") !=
        std::string::npos);
  CHECK(parse_error(package + "[lib]\ndefines = [\"A=1\\nB\"]\n").message.find("line break") !=
        std::string::npos);
  CHECK(parse_ok(package + "[build]\ndefines = ['A=\"#1\\\\\"']\n").defines.size() == 1);
}
