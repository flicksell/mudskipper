// [lib], [[bin]] and [[test]] tables: what each overrides, glob matching and their errors.
#include "doctest/doctest.h"

#include <array>
#include <string>
#include <vector>

#include "helpers.hpp"

using namespace model_test;

namespace {

// The library sources that one glob picks out of `files`: none is an error that names the glob.
Strings glob(const std::string& pattern, const Strings& files) {
  const mud::Manifest m = manifest("[lib]\nsources = ['" + pattern + "']\n");
  if (const auto p = mud::resolve_package(m, files)) {
    REQUIRE(p->library.has_value());
    CHECK_FALSE(p->library->sources.empty());
    return p->library->sources;
  }
  CHECK(resolve_error(m, files).message ==
        "`sources` of library `game` matches no source file: `" + pattern + "`");
  return {};
}

const Strings tree = {"a.cpp",       "lib/a.cpp",     "lib/a.hpp",   "lib/ab.cpp",
                      "lib/b.cc",    "lib/notes.txt", "lib/x/c.cpp", "lib/x/y/d.cpp",
                      "lib/x/y/e.c", "other/f.cpp"};

} // namespace

TEST_CASE("model: `*` matches within one path segment") {
  CHECK(glob("lib/*.cpp", tree) == Strings{"lib/a.cpp", "lib/ab.cpp"});
  CHECK(glob("*.cpp", tree) == Strings{"a.cpp"});
  CHECK(glob("lib/*/c.cpp", tree) == Strings{"lib/x/c.cpp"});
  CHECK(glob("lib/*/d.cpp", tree).empty());
  CHECK(glob("*/*.cpp", tree) == Strings{"lib/a.cpp", "lib/ab.cpp", "other/f.cpp"});
  // It may match nothing at all, and there may be several in a segment.
  CHECK(glob("lib/a*.cpp", tree) == Strings{"lib/a.cpp", "lib/ab.cpp"});
  CHECK(glob("lib/*b.c*", tree) == Strings{"lib/ab.cpp", "lib/b.cc"});
  CHECK(glob("lib/*", tree) == Strings{"lib/a.cpp", "lib/ab.cpp", "lib/b.cc"});
  CHECK(glob("*", tree) == Strings{"a.cpp"});
}

TEST_CASE("model: repeated `**` segments match in one pass, without backtracking") {
  std::string deep;
  for (int i = 0; i < 30; ++i) deep += "d" + std::to_string(i) + "/";
  deep += "file.cpp";
  std::string stars;
  for (int i = 0; i < 20; ++i) stars += "**/";
  // Trying every split of the path between the `**` would take longer than the universe.
  CHECK(glob(stars + "nomatch.cpp", {deep}).empty());
  CHECK(glob(stars + "file.cpp", {deep}) == Strings{deep});
  CHECK(glob(stars + "d29/" + stars + "file.cpp", {deep}) == Strings{deep});
  CHECK(glob(stars + "d29/" + stars + "d0/file.cpp", {deep}).empty());
}

TEST_CASE("model: `**` matches across path segments, none included") {
  CHECK(glob("lib/**/*.cpp", tree) ==
        Strings{"lib/a.cpp", "lib/ab.cpp", "lib/x/c.cpp", "lib/x/y/d.cpp"});
  CHECK(glob("**/*.cpp", tree) ==
        Strings{"a.cpp", "lib/a.cpp", "lib/ab.cpp", "lib/x/c.cpp", "lib/x/y/d.cpp", "other/f.cpp"});
  CHECK(glob("**/*.c", tree) == Strings{"lib/x/y/e.c"});
  CHECK(glob("lib/**", tree) == Strings{"lib/a.cpp", "lib/ab.cpp", "lib/b.cc", "lib/x/c.cpp",
                                        "lib/x/y/d.cpp", "lib/x/y/e.c"});
  CHECK(glob("lib/x/**/d.cpp", tree) == Strings{"lib/x/y/d.cpp"});
  CHECK(glob("lib/**/y/*.cpp", tree) == Strings{"lib/x/y/d.cpp"});
  CHECK(glob("lib/**/**/d.cpp", tree) == Strings{"lib/x/y/d.cpp"});
  CHECK(glob("**/y/**", tree) == Strings{"lib/x/y/d.cpp", "lib/x/y/e.c"});
  CHECK(glob("**", tree).size() == 8);
  CHECK(glob("**/x/d.cpp", tree).empty());
}

TEST_CASE("model: `?` matches exactly one character of a segment") {
  CHECK(glob("lib/?.cpp", tree) == Strings{"lib/a.cpp"});
  CHECK(glob("lib/??.cpp", tree) == Strings{"lib/ab.cpp"});
  CHECK(glob("lib/?.c?", tree) == Strings{"lib/b.cc"});
  CHECK(glob("lib/?/c.cpp", tree) == Strings{"lib/x/c.cpp"});
  CHECK(glob("lib?a.cpp", tree).empty());
  CHECK(glob("lib/a.cpp?", tree).empty());
  CHECK(glob("lib/?/?/?.?", tree) == Strings{"lib/x/y/e.c"});
}

TEST_CASE("model: everything else in a glob matches itself") {
  CHECK(glob("lib/x/y/d.cpp", tree) == Strings{"lib/x/y/d.cpp"});
  CHECK(glob("LIB/*.cpp", tree).empty());
  CHECK(glob("lib/a.cp", tree).empty());
  CHECK(glob("lib", tree).empty());
  CHECK(glob("gen/[ab].cpp", {"gen/a.cpp", "gen/[ab].cpp"}) == Strings{"gen/[ab].cpp"});
}

TEST_CASE("model: a `*` gives back characters when the rest of the segment needs them") {
  const Strings files = {"t/aba.cpp", "t/abab.cpp", "t/abxabab.cpp", "t/xab.cpp"};
  CHECK(glob("t/*ab*ab.cpp", files) == Strings{"t/abab.cpp", "t/abxabab.cpp"});
  CHECK(glob("t/*ab.cpp", files) == Strings{"t/abab.cpp", "t/abxabab.cpp", "t/xab.cpp"});
  CHECK(glob("t/a*a*.cpp", files) == Strings{"t/aba.cpp", "t/abab.cpp", "t/abxabab.cpp"});
}

TEST_CASE("model: globs pick source files only, each once") {
  const mud::Package p = resolve_ok(
      manifest("[lib]\nsources = [\"lib/*\", \"lib/a.cpp\", \"other/**\", \"lib/*.cpp\"]\n"), tree);
  CHECK(p.library->sources == Strings{"lib/a.cpp", "lib/ab.cpp", "lib/b.cc", "other/f.cpp"});
}

TEST_CASE("model: every glob matches a source file, and is of a form there is") {
  const Strings files = {"src/a.cpp", "src/b.cpp", "src/x.swift", "tools/t.cpp"};
  const auto error = [&](const std::string& globs) {
    return resolve_error(manifest("[lib]\nsources = [" + globs + "]\n"), files);
  };
  // One glob that matches nothing beside others that do, with what it may have been meant to be.
  // The forms there are is said each time.
  for (const auto& [globs, wrong, hint] : std::vector<std::array<std::string, 3>>{
           {"'src/a.cpp', 'src/bb.cpp'", "src/bb.cpp", ""},
           {"'src/*.cpp', '!src/b.cpp'", "!src/b.cpp", ""},
           {"'src/{a,b}.cpp'", "src/{a,b}.cpp", ""},
           {"'src/[ab].cpp'", "src/[ab].cpp", ""},
           {"'src'", "src", "`src` is a folder: write `src/**`"},
           {"'src/a.cpp', 'src/x.swift'", "src/x.swift", "`src/x.swift` is not one: source files end in"},
           {"'src/*.swift'", "src/*.swift", "`src/x.swift` is not one: source files end in"},
           {"'SRC/*.cpp'", "SRC/*.cpp", "`src/a.cpp` differs from it in upper and lower case"}}) {
    CAPTURE(globs);
    CHECK(error(globs).message ==
          "`sources` of library `game` matches no source file: `" + wrong + "`");
    CHECK(error(globs).help.starts_with(hint.empty() ? "a pattern is a path" : hint));
    CHECK(error(globs).help.find("there is no `!`, `{}` or `[]`") != std::string::npos);
  }
  // `**` is a part of its own: beside other characters it would silently be a `*`.
  CHECK(error("'src/**.cpp'").message ==
        "`sources` of library `game` has `**` beside other characters: `src/**.cpp`");

  // Executables and tests alike.
  CHECK(resolve_error(manifest("[[bin]]\nname = 't'\nmain = 'tools/t.cpp'\n"
                               "sources = ['src/utl.cpp']\n"),
                      files)
            .message == "`sources` of executable `t` matches no source file: `src/utl.cpp`");
  CHECK(resolve_error(manifest("[[test]]\nname = 't'\nmain = 'tools/t.cpp'\n"
                               "sources = ['helpers/*.cpp']\n"),
                      files)
            .message == "`sources` of test `t` matches no source file: `helpers/*.cpp`");

  // A glob whose files all belong to an executable has matched them.
  const mud::Package p = resolve_ok(
      manifest("[lib]\nsources = ['src/**/*.cpp']\n"), {"include/game.hpp", "src/main.cpp"});
  CHECK(p.library->lib_type == mud::LibType::header_only);
}

TEST_CASE("model: [lib].sources replaces the default source set") {
  const Strings files = {"extra/more.cpp", "src/deep/x.cpp", "src/main.cpp", "src/world.cpp",
                         "tests/t.cpp"};
  mud::Package p = resolve_ok(manifest("[lib]\nsources = [\"extra/*.cpp\"]\n"), files);
  CHECK(p.library->sources == Strings{"extra/more.cpp"});
  CHECK(p.library->lib_type == mud::LibType::static_lib);
  // Only the library's sources changed: the executable and the test are still discovered.
  CHECK(names(p.executables) == Strings{"game"});
  CHECK(names(p.tests) == Strings{"t"});

  // A file that belongs to an executable or a test never goes into the library as well.
  p = resolve_ok(manifest("[lib]\nsources = [\"src/**/*.cpp\"]\n"), files);
  CHECK(p.library->sources == Strings{"src/deep/x.cpp", "src/world.cpp"});
  p = resolve_ok(manifest("[lib]\nsources = [\"**/*.cpp\"]\n"), files);
  CHECK(p.library->sources == Strings{"extra/more.cpp", "src/deep/x.cpp", "src/world.cpp"});

  // No sources at all makes it header-only.
  p = resolve_ok(manifest("[lib]\nsources = []\n"), files);
  CHECK(p.library->sources.empty());
  CHECK(p.library->lib_type == mud::LibType::header_only);
  CHECK(p.library->private_includes.empty());
}

TEST_CASE("model: [lib].include replaces the default include directory") {
  const Strings files = {"include/game.hpp", "src/world.cpp"};
  mud::Package p =
      resolve_ok(manifest("[lib]\ninclude = [\"z_api\", \"include\", \"api\", \"api\"]\n"), files);
  CHECK(p.library->public_includes == Strings{"api", "include", "z_api"});
  CHECK(p.library->private_includes == Strings{"src"});
  // Only the include directories changed: the sources are still the default.
  CHECK(p.library->sources == Strings{"src/world.cpp"});

  p = resolve_ok(manifest("[lib]\ninclude = []\n"), files);
  CHECK(p.library->public_includes.empty());

  // Without [lib].include, the default applies only when include/ exists.
  p = resolve_ok(manifest("[lib]\n"), {"src/world.cpp"});
  CHECK(p.library->public_includes.empty());
}

TEST_CASE("model: [lib] makes the library exist") {
  const mud::Package p = resolve_ok(manifest("[lib]\n"), {"src/main.cpp"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->lib_type == mud::LibType::header_only);
  CHECK(p.library->sources.empty());
  CHECK(p.library->public_includes.empty());
  CHECK(p.library->private_includes.empty());

  // Even alone, so the package has something to build.
  CHECK(resolve_ok(manifest("[lib]\n"), {}).library.has_value());
}

TEST_CASE("model: [lib].defines are the library's public definitions") {
  const mud::Package p = resolve_ok(
      manifest("[build]\ndefines = [\"PRIVATE=1\"]\n[lib]\ndefines = [\"Z_API=1\", \"A_API\"]\n"),
      {"src/main.cpp", "src/world.cpp", "tests/t.cpp"});
  CHECK(p.library->public_defines == Strings{"Z_API=1", "A_API"});
  CHECK(p.executables[0].public_defines.empty());
  CHECK(p.tests[0].public_defines.empty());
}

TEST_CASE("model: the library type is the stated one, else it follows the sources") {
  const Strings with_sources = {"include/game.hpp", "src/world.cpp"};
  const Strings without_sources = {"include/game.hpp", "src/main.cpp"};

  CHECK(resolve_ok(manifest("[lib]\n"), with_sources).library->lib_type ==
        mud::LibType::static_lib);
  CHECK(resolve_ok(manifest("[lib]\ntype = \"static\"\n"), with_sources).library->lib_type ==
        mud::LibType::static_lib);
  CHECK(resolve_ok(manifest("[lib]\ntype = \"shared\"\n"), with_sources).library->lib_type ==
        mud::LibType::shared_lib);
  CHECK(resolve_ok(manifest("[lib]\n"), without_sources).library->lib_type ==
        mud::LibType::header_only);
  CHECK(
      resolve_ok(manifest("[lib]\ntype = \"header-only\"\n"), without_sources).library->lib_type ==
      mud::LibType::header_only);
}

TEST_CASE("model: a library that is not header-only needs sources") {
  for (const char* type : {"static", "shared"}) {
    CAPTURE(type);
    const mud::Manifest m = manifest(std::string("[lib]\ntype = \"") + type + "\"\n");
    mud::Error error = resolve_error(m, {"include/game.hpp", "src/main.cpp"});
    CHECK(error.message == "library `game` has no source files");
    CHECK(error.help.find("header-only") != std::string::npos);
    error = resolve_error(m, {});
    CHECK(error.message == "library `game` has no source files");
  }
  const mud::Error error = resolve_error(
      manifest("[lib]\ntype = \"static\"\nsources = []\n"), {"src/a.cpp"});
  CHECK(error.message == "library `game` has no source files");
}

TEST_CASE("model: a library stated header-only cannot have sources") {
  const mud::Manifest m = manifest("[lib]\ntype = \"header-only\"\n");
  const mud::Error error =
      resolve_error(m, {"include/game.hpp", "src/detail.cpp", "src/world.cpp"});
  CHECK(error.message ==
        "library `game` is header-only but has source files, such as `src/detail.cpp`");
  CHECK(error.help.find("sources = []") != std::string::npos);

  const mud::Package p = resolve_ok(manifest("[lib]\ntype = \"header-only\"\nsources = []\n"),
                                    {"include/game.hpp", "src/detail.cpp"});
  CHECK(p.library->lib_type == mud::LibType::header_only);
}

TEST_CASE("model: [[bin]] tables switch off executable discovery only") {
  const mud::Package p =
      resolve_ok(manifest(R"(
[[bin]]
name = "tool"
main = "tools/tool.cpp"
sources = ["tools/support/*.cpp"]
)"),
                 {"include/game.hpp", "src/bin/other.cpp", "src/main.cpp", "src/world.cpp",
                  "tests/t.cpp", "tools/support/a.cpp", "tools/support/b.cpp",
                  "tools/support/readme.md", "tools/tool.cpp", "tools/unused.cpp"});
  REQUIRE(names(p.executables) == Strings{"tool"});
  CHECK(p.executables[0].kind == mud::TargetKind::executable);
  CHECK(p.executables[0].cmake_name == "bin_tool");
  CHECK(p.executables[0].sources ==
        Strings{"tools/support/a.cpp", "tools/support/b.cpp", "tools/tool.cpp"});
  CHECK(p.executables[0].private_includes == Strings{"src"});

  // Tests and the library are still found by convention. The files in an executable's
  // conventional place stay out of the library even though they are no longer executables.
  CHECK(names(p.tests) == Strings{"t"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->sources == Strings{"src/world.cpp"});
  CHECK(p.library->public_includes == Strings{"include"});
}

TEST_CASE("model: [[test]] tables switch off test discovery only") {
  const mud::Package p =
      resolve_ok(manifest(R"(
[[test]]
name = "parse"
main = "checks/parse.cpp"
sources = ["checks/support/**"]
)"),
                 {"checks/parse.cpp", "checks/support/deep/b.cc", "checks/support/a.cpp",
                  "src/main.cpp", "src/world.cpp", "tests/ignored.cpp"});
  REQUIRE(names(p.tests) == Strings{"parse"});
  CHECK(p.tests[0].kind == mud::TargetKind::test);
  CHECK(p.tests[0].cmake_name == "test_parse");
  CHECK(p.tests[0].sources ==
        Strings{"checks/parse.cpp", "checks/support/a.cpp", "checks/support/deep/b.cc"});
  CHECK(p.tests[0].private_includes == Strings{"src", "tests"});

  CHECK(names(p.executables) == Strings{"game"});
  CHECK(p.library->sources == Strings{"src/world.cpp"});
}

TEST_CASE("model: explicit targets are sorted by name") {
  const mud::Package p =
      resolve_ok(manifest(R"(
[[bin]]
name = "zebra"
main = "src/zebra.cpp"
[[bin]]
name = "apple"
main = "src/apple.cpp"
[[test]]
name = "late"
main = "tests/late.cpp"
[[test]]
name = "early"
main = "tests/early.cpp"
)"),
                 {"src/apple.cpp", "src/zebra.cpp", "tests/early.cpp", "tests/late.cpp"});
  CHECK(names(p.executables) == Strings{"apple", "zebra"});
  CHECK(names(p.tests) == Strings{"early", "late"});
  // Their mains are theirs alone, so there is no library.
  CHECK_FALSE(p.library.has_value());
}

TEST_CASE("model: a target's sources are its main and its globs, sorted, each once") {
  const mud::Package p =
      resolve_ok(manifest(R"(
[[bin]]
name = "tool"
main = "src/tool.cpp"
sources = ["src/*.cpp", "src/tool.cpp", "aaa/*.cpp"]
)"),
                 {"aaa/first.cpp", "src/helper.cpp", "src/tool.cpp", "src/tool.hpp"});
  CHECK(p.executables[0].sources == Strings{"aaa/first.cpp", "src/helper.cpp", "src/tool.cpp"});
  // Sources given to an executable are for that executable only.
  CHECK_FALSE(p.library.has_value());
}

TEST_CASE("model: a `main` that does not exist is an error") {
  mud::Error error = resolve_error(manifest("[[bin]]\nname = \"tool\"\nmain = \"src/tool.cpp\"\n"),
                                   {"src/main.cpp", "src/tools.cpp"});
  CHECK(error.message == "`main` of executable `tool` does not exist: `src/tool.cpp`");
  CHECK(error.help == "check the [[bin]] table in mud.toml");

  error = resolve_error(manifest("[[test]]\nname = \"parse\"\nmain = \"tests/parse.cpp\"\n"),
                        {"src/main.cpp"});
  CHECK(error.message == "`main` of test `parse` does not exist: `tests/parse.cpp`");
  CHECK(error.help == "check the [[test]] table in mud.toml");

  // A hidden file does not exist as far as the conventions go.
  error = resolve_error(manifest("[[bin]]\nname = \"tool\"\nmain = \".tools/tool.cpp\"\n"),
                        {".tools/tool.cpp"});
  CHECK(error.message == "`main` of executable `tool` does not exist: `.tools/tool.cpp`");
}

TEST_CASE("model: a `main` must be a source file") {
  const mud::Error error = resolve_error(
      manifest("[[bin]]\nname = \"tool\"\nmain = \"src/tool.hpp\"\n"), {"src/tool.hpp"});
  CHECK(error.message ==
        "`main` of executable `tool` is not a C or C++ source file: `src/tool.hpp`");
}

TEST_CASE("model: two tables of one kind with the same name is an error") {
  mud::Error error = resolve_error(manifest(R"(
[[bin]]
name = "tool"
main = "src/a.cpp"
[[bin]]
name = "other"
main = "src/c.cpp"
[[bin]]
name = "tool"
main = "src/b.cpp"
)"),
                                   {"src/a.cpp", "src/b.cpp", "src/c.cpp"});
  CHECK(error.message == "two executables are named `tool`");
  CHECK(error.help == "`src/a.cpp` and `src/b.cpp` need different names");

  error = resolve_error(manifest(R"(
[[test]]
name = "t"
main = "tests/a.cpp"
[[test]]
name = "t"
main = "tests/b.cpp"
)"),
                        {"tests/a.cpp", "tests/b.cpp"});
  CHECK(error.message == "two tests are named `t`");

  // The same name in different kinds is fine.
  const mud::Package p = resolve_ok(manifest(R"(
[[bin]]
name = "game"
main = "src/a.cpp"
[[test]]
name = "game"
main = "tests/a.cpp"
)"),
                                    {"src/a.cpp", "src/lib.cpp", "tests/a.cpp"});
  CHECK(p.library->cmake_name == "game");
  CHECK(p.executables[0].cmake_name == "bin_game");
  CHECK(p.tests[0].cmake_name == "test_game");
}

TEST_CASE("model: a manifest built by hand resolves like a parsed one") {
  mud::Manifest m;
  m.name = "kit";
  m.version = "1.0.0";
  m.bins.push_back({"kit-cli", "cli/main.cpp", {"cli/**/*.cpp"}});
  const mud::Package p = resolve_ok(m, {"cli/commands/run.cpp", "cli/main.cpp", "src/kit.cpp"});
  CHECK(p.library->name == "kit");
  CHECK(p.library->sources == Strings{"src/kit.cpp"});
  CHECK(p.executables[0].cmake_name == "bin_kit-cli");
  CHECK(p.executables[0].sources == Strings{"cli/commands/run.cpp", "cli/main.cpp"});
}
