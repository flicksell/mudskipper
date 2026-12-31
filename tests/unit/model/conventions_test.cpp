// Layout conventions with no [lib], [[bin]] or [[test]] tables, and the target model.
#include "doctest/doctest.h"

#include <string>
#include <utility>
#include <vector>

#include "helpers.hpp"

using namespace model_test;

TEST_CASE("model: the example project of the contracts") {
  const mud::Package p = resolve_ok(
      manifest("cpp = 23\n"), {"build.cmake", "include/game/world.hpp", "mud.toml", "src/main.cpp",
                               "src/physics.cpp", "src/world.cpp", "tests/world.cpp"});
  CHECK(p.manifest.name == "game");
  CHECK(p.manifest.cpp == 23);

  REQUIRE(p.library.has_value());
  CHECK(p.library->kind == mud::TargetKind::library);
  CHECK(p.library->name == "game");
  CHECK(p.library->cmake_name == "game");
  CHECK(p.library->lib_type == mud::LibType::static_lib);
  CHECK(p.library->sources == Strings{"src/physics.cpp", "src/world.cpp"});
  CHECK(p.library->public_includes == Strings{"include"});
  CHECK(p.library->private_includes == Strings{"src"});
  CHECK(p.library->public_defines.empty());

  REQUIRE(p.executables.size() == 1);
  CHECK(p.executables[0].kind == mud::TargetKind::executable);
  CHECK(p.executables[0].name == "game");
  CHECK(p.executables[0].cmake_name == "bin_game");
  CHECK(p.executables[0].sources == Strings{"src/main.cpp"});
  CHECK(p.executables[0].public_includes.empty());
  CHECK(p.executables[0].private_includes == Strings{"src"});
  CHECK(p.executables[0].public_defines.empty());

  REQUIRE(p.tests.size() == 1);
  CHECK(p.tests[0].kind == mud::TargetKind::test);
  CHECK(p.tests[0].name == "world");
  CHECK(p.tests[0].cmake_name == "test_world");
  CHECK(p.tests[0].sources == Strings{"tests/world.cpp"});
  CHECK(p.tests[0].public_includes.empty());
  CHECK(p.tests[0].private_includes == Strings{"src", "tests"});

  CHECK(p.script == "build.cmake");
}

TEST_CASE("model: src/main is an executable named after the package, and nothing else") {
  const mud::Package p = resolve_ok({"mud.toml", "src/main.cpp"});
  CHECK_FALSE(p.library.has_value());
  CHECK(names(p.executables) == Strings{"game"});
  CHECK(p.tests.empty());
  CHECK_FALSE(p.script.has_value());
}

TEST_CASE("model: source files are recognised by their extension") {
  const mud::Package p = resolve_ok({"src/a.cpp", "src/b.cc", "src/c.cxx", "src/d.c++", "src/e.c",
                                     "src/f.h", "src/g.hpp", "src/h.CPP", "src/i.C", "src/j.txt",
                                     "src/cpp", "src/k.cpp.bak", "src/l.swift", "src/m.cppx"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->sources ==
        Strings{"src/a.cpp", "src/b.cc", "src/c.cxx", "src/d.c++", "src/e.c"});

  for (const char* extension : {"cpp", "cc", "cxx", "c++", "c"}) {
    CAPTURE(extension);
    const std::string e = extension;
    const mud::Package each = resolve_ok({"src/main." + e, "src/bin/tool." + e, "tests/unit." + e});
    CHECK(names(each.executables) == Strings{"game", "tool"});
    CHECK(each.executables[0].sources == Strings{"src/main." + e});
    CHECK(names(each.tests) == Strings{"unit"});
    CHECK_FALSE(each.library.has_value());
  }
  // A header named main is not an executable.
  CHECK(resolve_ok({"src/main.hpp", "src/a.cpp"}).executables.empty());
}

TEST_CASE("model: src/bin/<name> is an executable named <name>") {
  const mud::Package p = resolve_ok({"src/bin/server.cpp", "src/bin/client.cc", "src/main.cpp"});
  REQUIRE(names(p.executables) == Strings{"client", "game", "server"});
  CHECK(p.executables[0].cmake_name == "bin_client");
  CHECK(p.executables[0].sources == Strings{"src/bin/client.cc"});
  CHECK(p.executables[1].cmake_name == "bin_game");
  CHECK(p.executables[2].cmake_name == "bin_server");
  CHECK(p.executables[2].sources == Strings{"src/bin/server.cpp"});
  CHECK_FALSE(p.library.has_value());
}

TEST_CASE("model: only the convention's exact places make executables and tests") {
  const mud::Package p = resolve_ok({"src/bin/sub/deep.cpp", "src/sub/main.cpp", "src/util.cpp",
                                     "tests/sub/helper.cpp", "tests/unit.cpp", "main.cpp",
                                     "bin/x.cpp", "other/src/main.cpp"});
  CHECK(p.executables.empty());
  CHECK(names(p.tests) == Strings{"unit"});
  CHECK(p.tests[0].sources == Strings{"tests/unit.cpp"});
  REQUIRE(p.library.has_value());
  // Every other source file under src/ belongs to the library, except all of src/bin/.
  CHECK(p.library->sources == Strings{"src/sub/main.cpp", "src/util.cpp"});
}

TEST_CASE("model: the name is the file name without its last extension") {
  const mud::Package p =
      resolve_ok({"src/bin/Tool.v2.cpp", "tests/io.file.cpp", "tests/WorldTest.cpp"});
  CHECK(names(p.executables) == Strings{"Tool.v2"});
  CHECK(p.executables[0].cmake_name == "bin_Tool.v2");
  CHECK(names(p.tests) == Strings{"WorldTest", "io.file"});
  CHECK(p.tests[1].cmake_name == "test_io.file");
}

TEST_CASE("model: hidden files and folders are skipped") {
  const mud::Package p = resolve_ok({".git/src/main.cpp", ".mud/gen/x.cpp", "src/.cache/x.cpp",
                                     "src/.hidden.cpp", "src/main.cpp", "tests/.t.cpp",
                                     "include/.keep", ".build.cmake", "src/bin/.tool.cpp"});
  CHECK(names(p.executables) == Strings{"game"});
  CHECK(p.tests.empty());
  CHECK_FALSE(p.library.has_value());
  CHECK_FALSE(p.script.has_value());
}

TEST_CASE("model: the library exists when it has sources") {
  const mud::Package p = resolve_ok({"src/world.cpp", "src/deep/er/physics.c"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->lib_type == mud::LibType::static_lib);
  CHECK(p.library->sources == Strings{"src/deep/er/physics.c", "src/world.cpp"});
  CHECK(p.library->public_includes.empty());
  CHECK(p.library->private_includes == Strings{"src"});
  CHECK(p.executables.empty());
  CHECK(p.tests.empty());
}

TEST_CASE("model: the library exists when include/ exists, and is header-only without sources") {
  const mud::Package p = resolve_ok({"include/game/game.hpp"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->lib_type == mud::LibType::header_only);
  CHECK(p.library->name == "game");
  CHECK(p.library->cmake_name == "game");
  CHECK(p.library->sources.empty());
  CHECK(p.library->public_includes == Strings{"include"});
  CHECK(p.library->private_includes.empty());

  // An executable and a test next to it do not make it a compiled library.
  const mud::Package with_main = resolve_ok({"include/game.hpp", "src/main.cpp", "tests/t.cpp"});
  REQUIRE(with_main.library.has_value());
  CHECK(with_main.library->lib_type == mud::LibType::header_only);
  CHECK(with_main.library->sources.empty());
}

TEST_CASE("model: include/ must be a folder at the project root") {
  CHECK_FALSE(resolve_ok({"src/main.cpp", "include"}).library.has_value());
  CHECK_FALSE(resolve_ok({"src/main.cpp", "src/include/x.hpp"}).library.has_value());
  CHECK_FALSE(resolve_ok({"src/main.cpp", "includes/x.hpp"}).library.has_value());
}

TEST_CASE("model: the library, an executable and a test can share a name") {
  const mud::Package p =
      resolve_ok({"src/bin/game.cpp", "src/world.cpp", "tests/game.cpp", "tests/world.cpp"});
  REQUIRE(p.library.has_value());
  CHECK(p.library->cmake_name == "game");
  CHECK(p.executables[0].cmake_name == "bin_game");
  CHECK(p.tests[0].cmake_name == "test_game");
  CHECK(p.tests[1].cmake_name == "test_world");
}

TEST_CASE("model: the result does not depend on the order of the file list") {
  const Strings sorted = {"build.cmake",   "include/a.hpp", "src/alpha.cpp",
                          "src/bin/a.cpp", "src/bin/b.cpp", "src/main.cpp",
                          "src/zeta.cpp",  "tests/a.cpp",   "tests/z.cpp"};
  const Strings shuffled = {"tests/z.cpp",   "src/zeta.cpp", "tests/a.cpp",   "src/bin/b.cpp",
                            "src/alpha.cpp", "src/zeta.cpp", "src/bin/a.cpp", "src/main.cpp",
                            "build.cmake",   "include/a.hpp"};
  for (const Strings& files : {sorted, shuffled}) {
    const mud::Package p = resolve_ok(files);
    REQUIRE(p.library.has_value());
    CHECK(p.library->sources == Strings{"src/alpha.cpp", "src/zeta.cpp"});
    CHECK(names(p.executables) == Strings{"a", "b", "game"});
    CHECK(names(p.tests) == Strings{"a", "z"});
    CHECK(p.script == "build.cmake");
  }
}

TEST_CASE("model: the script is build.cmake when that file exists at the root") {
  CHECK(resolve_ok({"src/main.cpp", "build.cmake"}).script == "build.cmake");
  CHECK_FALSE(resolve_ok({"src/main.cpp"}).script.has_value());
  CHECK_FALSE(resolve_ok({"src/main.cpp", "cmake/build.cmake"}).script.has_value());
  CHECK_FALSE(resolve_ok({"src/main.cpp", "build.cmake.in"}).script.has_value());
}

TEST_CASE("model: [cmake].script names the script, which must exist") {
  const mud::Manifest m = manifest("[cmake]\nscript = \"cmake/extra.cmake\"\n");
  CHECK(resolve_ok(m, {"src/main.cpp", "cmake/extra.cmake"}).script == "cmake/extra.cmake");
  // It replaces the default even when build.cmake is there too.
  CHECK(resolve_ok(m, {"src/main.cpp", "cmake/extra.cmake", "build.cmake"}).script ==
        "cmake/extra.cmake");

  const mud::Error error = resolve_error(m, {"src/main.cpp", "build.cmake"});
  CHECK(error.message == "the script named by `cmake.script` does not exist: `cmake/extra.cmake`");
}

TEST_CASE("model: a package with nothing to build is an error") {
  for (const Strings& files :
       {Strings{}, Strings{"mud.toml", "README.md"}, Strings{"lib/a.cpp"}, Strings{"src/notes.txt"},
        Strings{"src/game.hpp"}, Strings{"tests/sub/x.cpp"}, Strings{".hidden/src/main.cpp"},
        Strings{"build.cmake"}}) {
    const mud::Error error = resolve_error(files);
    CHECK(error.message == "package `game` has nothing to build");
    CHECK(error.help.find("src/main.cpp") != std::string::npos);
  }
}

TEST_CASE("model: two discovered targets of one kind with the same name is an error") {
  mud::Error error = resolve_error({"src/main.cc", "src/main.cpp"});
  CHECK(error.message == "two executables are named `game`");
  CHECK(error.help == "`src/main.cc` and `src/main.cpp` need different names");

  error = resolve_error({"src/bin/game.cpp", "src/main.cpp"});
  CHECK(error.message == "two executables are named `game`");
  CHECK(error.help == "`src/bin/game.cpp` and `src/main.cpp` need different names");

  error = resolve_error({"src/bin/tool.c", "src/bin/tool.cpp", "src/main.cpp"});
  CHECK(error.message == "two executables are named `tool`");

  error = resolve_error({"src/main.cpp", "tests/parse.cc", "tests/parse.cpp"});
  CHECK(error.message == "two tests are named `parse`");
  CHECK(error.help == "`tests/parse.cc` and `tests/parse.cpp` need different names");
}

TEST_CASE("model: names that differ only in case are one name, on every system") {
  mud::Error error = resolve_error({"tests/Parse.cc", "tests/parse.cpp"});
  CHECK(error.message == "test `Parse` and test `parse` have the same program file");
  CHECK(error.help.starts_with("`tests/Parse.cc` and `tests/parse.cpp` need different names: "));

  error = resolve_error({"src/bin/Tool.cc", "src/bin/other.cpp", "src/bin/tool.cpp"});
  CHECK(error.message == "executable `Tool` and executable `tool` have the same program file");
  CHECK(error.help.starts_with("`src/bin/Tool.cc` and `src/bin/tool.cpp` need different names: "));

  // One found in src/bin/ and the one named after the package.
  error = resolve_error({"src/bin/Game.cpp", "src/main.cpp"});
  CHECK(error.message == "executable `Game` and executable `game` have the same program file");
}

TEST_CASE("model: names of targets of different kinds may not come to one file or CMake target") {
  mud::Error error = resolve_error({"src/bin/Test_x.cpp", "tests/x.cpp"});
  CHECK(error.message == "executable `Test_x` and test `x` have the same program file");
  CHECK(error.help.find("the program of the test is `test_x`") != std::string::npos);
  CHECK_FALSE(mud::resolve_package(manifest(), {"src/bin/test_x.cpp", "tests/x.cpp"}).has_value());

  mud::Manifest named = manifest();
  named.name = "bin_tool";
  error = resolve_error(named, {"src/a.cpp", "src/bin/tool.cpp"});
  CHECK(error.message ==
        "library `bin_tool` and executable `tool` are both the CMake target `bin_tool`");
  CHECK(error.help == "give `src/bin/tool.cpp` another name, or the package");
}

TEST_CASE("model: a discovered name must be usable in a CMake target name") {
  mud::Error error = resolve_error({"tests/my test.cpp"});
  CHECK(error.message == "`my test` from `tests/my test.cpp` is not a valid test name");
  CHECK(error.help.find("[[test]]") != std::string::npos);

  error = resolve_error({"src/bin/a,b.cpp"});
  CHECK(error.message == "`a,b` from `src/bin/a,b.cpp` is not a valid executable name");
  CHECK(error.help.find("[[bin]]") != std::string::npos);
}

TEST_CASE("model: `$<` in the path of a target's file is an error") {
  const std::vector<std::pair<std::string, Strings>> cases = {
      // Files found on disk. A path written in the manifest is rejected earlier, by the
      // manifest module.
      {"", {"src/main.cpp", "src/a$<1:b>.cpp"}}, // a library source
      {"[[bin]]\nname = 'x'\nmain = 'src/x.cpp'\nsources = ['more/**']\n",
       {"src/x.cpp", "more/dir$</y.cpp"}},
  };
  for (const auto& [rest, files] : cases) {
    CAPTURE(rest);
    CAPTURE(files.back());
    const mud::Error error = resolve_error(manifest(rest), files);
    CHECK(error.message.find(files.back()) != std::string::npos);
    CHECK(error.message.find("generator expression") != std::string::npos);
  }
  // A `$` or a `<` alone is fine.
  CHECK(resolve_ok({"src/main.cpp", "src/a$b.cpp", "src/c<d.cpp"}).library->sources ==
        Strings{"src/a$b.cpp", "src/c<d.cpp"});
  // A file that is in no target is not looked at.
  CHECK(resolve_ok({"src/main.cpp", "docs/$<x>.cpp", "src/notes$<.txt"}).library == std::nullopt);
}

TEST_CASE("model: a library cannot have a name of CMake's own or of a dependency") {
  for (const char* name : {"all", "clean", "edit_cache", "help", "install", "preinstall",
                           "rebuild_cache", "test"}) {
    CAPTURE(name);
    mud::Manifest from = manifest();
    from.name = name;
    CHECK(resolve_error(from, {"src/a.cpp"}).message ==
          "a library cannot be named `" + std::string(name) +
              "`: CMake has a target of that name in every build");
    CHECK(resolve_ok(from, {"src/main.cpp"}).executables.size() == 1);
  }
  mud::Manifest from = manifest("[dev-dependencies]\nfmt = \"12\"\n");
  from.name = "fmt";
  CHECK(resolve_error(from, {"src/a.cpp"}).message ==
        "the library `fmt` has the name of its dependency `fmt`");
  CHECK(resolve_ok(from, {"src/main.cpp"}).executables.size() == 1);
}

TEST_CASE("sources that only some systems tell apart") {
  const auto apart = [](const Strings& files) {
    return mud::check_source_case(resolve_ok(files));
  };
  CHECK(apart({"src/main.cpp", "src/util.cpp", "src/a/util.cpp"}).has_value());
  const auto same = apart({"src/Util.cpp", "src/main.cpp", "src/util.cpp"});
  REQUIRE_FALSE(same.has_value());
  CHECK(same.error().message ==
        "the sources `src/Util.cpp` and `src/util.cpp` of library `game` differ only in case");
}
