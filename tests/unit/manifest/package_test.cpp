// [package], [build] and the parsing rules shared by every table.
#include "doctest/doctest.h"

#include <string>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

std::string with_name(const std::string& name) {
  return "[package]\nname = \"" + name + "\"\nversion = \"0.1.0\"\n";
}
std::string with_version(const std::string& version) {
  return "[package]\nname = \"game\"\nversion = \"" + version + "\"\n";
}

} // namespace

TEST_CASE("manifest: a minimal manifest gets the defaults") {
  const mud::Manifest m = parse_ok(package);
  CHECK(m.name == "game");
  CHECK(m.version == "0.1.0");
  CHECK(m.cpp == 20);
  CHECK_FALSE(m.cpp_set);
  CHECK_FALSE(m.c.has_value());
  CHECK(m.defines.empty());
  CHECK(m.warnings == mud::Warnings::standard);
  CHECK_FALSE(m.warnings_as_errors);
  CHECK_FALSE(m.lib.has_value());
  CHECK(m.bins.empty());
  CHECK(m.tests.empty());
  CHECK(m.dependencies.empty());
  CHECK(m.dev_dependencies.empty());
  CHECK(m.cmake_options.empty());
  CHECK_FALSE(m.script.has_value());
}

TEST_CASE("manifest: every [package] key is accepted") {
  const mud::Manifest m = parse_ok(R"(
[package]
name = "my-game_2"
version = "1.2.3-beta.1"
cpp = 23
c = 17
description = "A game"
license = "MIT"
authors = ["Ada", "Grace"]
repository = "https://example.com/game"
)");
  CHECK(m.name == "my-game_2");
  CHECK(m.version == "1.2.3-beta.1");
  CHECK(m.cpp == 23);
  CHECK(m.cpp_set);
  CHECK(m.c == 17);
}

TEST_CASE("manifest: [package] is required") {
  CHECK(message("") == "mud.toml: missing required table [package]");
  CHECK(message("[build]\nwarnings = \"all\"\n") == "mud.toml: missing required table [package]");
}

TEST_CASE("manifest: name and version are required") {
  CHECK(message("[package]\nversion = \"0.1.0\"\n") ==
        "mud.toml:1: missing required key `package.name`");
  CHECK(message("\n\n[package]\nname = \"game\"\n") ==
        "mud.toml:3: missing required key `package.version`");
}

TEST_CASE("manifest: package name pattern") {
  for (const char* name : {"a", "game", "my-game_2", "g0", "x-", "x_"}) {
    CAPTURE(name);
    CHECK(parse_ok(with_name(name)).name == name);
  }
  CHECK(parse_ok(with_name(std::string(64, 'a'))).name.size() == 64);

  for (const char* name :
       {"", "Game", "gAme", "1game", "-x", "_x", "my game", "a.b", "a+b", "gäme"}) {
    CAPTURE(name);
    const mud::Error error = parse_error(with_name(name));
    CHECK(has(error.message, "mud.toml:2: `package.name` is not a valid name"));
    CHECK(has(error.help, "lower-case letter"));
  }
  CHECK(has(message(with_name(std::string(65, 'a'))), "is not a valid name"));
}

TEST_CASE("manifest: version pattern") {
  for (const char* version : {"0.1.0", "0.0.0", "1.2.3", "10.20.30", "1.0.0-alpha", "1.0.0-alpha.1",
                              "1.0.0-rc-1", "1.0.0-0", "2.0.0-Beta.2"}) {
    CAPTURE(version);
    CHECK(parse_ok(with_version(version)).version == version);
  }
  for (const char* version :
       {"", "1", "1.2", "1.2.3.4", "v1.2.3", "1.2.x", "1..3", ".1.2", "01.2.3", "1.02.3", "1.2.3-",
        "1.2.3-a..b", "1.2.3-a_b", "1.2.3+build", " 1.2.3", "1.2.3 ", "-1.2.3"}) {
    CAPTURE(version);
    const mud::Error error = parse_error(with_version(version));
    CHECK(has(error.message, "mud.toml:3: `package.version` is not a valid version"));
    CHECK(has(error.help, "MAJOR.MINOR.PATCH"));
  }
}

TEST_CASE("manifest: allowed cpp standards") {
  for (int cpp : {11, 14, 17, 20, 23, 26}) {
    CAPTURE(cpp);
    CHECK(parse_ok(package + "cpp = " + std::to_string(cpp) + "\n").cpp == cpp);
  }
  for (int cpp : {0, 3, 98, 18, 21, 27, 2023, -17}) {
    CAPTURE(cpp);
    CHECK(has(message(package + "cpp = " + std::to_string(cpp) + "\n"),
              "mud.toml:4: `package.cpp` must be one of 11, 14, 17, 20, 23, 26, found " +
                  std::to_string(cpp)));
  }
}

TEST_CASE("manifest: allowed c standards") {
  for (int c : {99, 11, 17, 23}) {
    CAPTURE(c);
    CHECK(parse_ok(package + "c = " + std::to_string(c) + "\n").c == c);
  }
  for (int c : {89, 90, 18, 20, 26}) {
    CAPTURE(c);
    CHECK(has(message(package + "c = " + std::to_string(c) + "\n"),
              "mud.toml:4: `package.c` must be one of 99, 11, 17, 23, found " + std::to_string(c)));
  }
}

TEST_CASE("manifest: a wrong type names the key, the expected type and the line") {
  CHECK(message("[package]\nname = 5\nversion = \"0.1.0\"\n") ==
        "mud.toml:2: `package.name` must be a string, found an integer");
  CHECK(message("[package]\nname = \"game\"\nversion = 1.0\n") ==
        "mud.toml:3: `package.version` must be a string, found a float");
  CHECK(message("[package]\nname = \"game\"\nversion = 2024-01-01\n") ==
        "mud.toml:3: `package.version` must be a string, found a date or time");
  CHECK(message(package + "cpp = \"23\"\n") ==
        "mud.toml:4: `package.cpp` must be an integer, found a string");
  CHECK(message(package + "cpp = 20.0\n") ==
        "mud.toml:4: `package.cpp` must be an integer, found a float");
  CHECK(message(package + "c = true\n") ==
        "mud.toml:4: `package.c` must be an integer, found a boolean");
  CHECK(message(package + "description = 1\n") ==
        "mud.toml:4: `package.description` must be a string, found an integer");
  CHECK(message(package + "license = true\n") ==
        "mud.toml:4: `package.license` must be a string, found a boolean");
  CHECK(message(package + "repository = []\n") ==
        "mud.toml:4: `package.repository` must be a string, found an array");
  CHECK(message(package + "authors = \"Ada\"\n") ==
        "mud.toml:4: `package.authors` must be an array of strings, found a string");
  CHECK(message(package + "authors = [\"Ada\",\n  7]\n") ==
        "mud.toml:5: `package.authors` must be an array of strings, found an integer");
  CHECK(message(package + "authors = { name = \"Ada\" }\n") ==
        "mud.toml:4: `package.authors` must be an array of strings, found a table");
}

TEST_CASE("manifest: a table of the wrong shape is a type error") {
  CHECK(message("package = \"game\"\n") == "mud.toml:1: `package` must be a table, found a string");
  CHECK(message("[[package]]\nname = \"game\"\n") ==
        "mud.toml:1: `package` must be a table, found an array");
  CHECK(message("build = 3\n" + package) ==
        "mud.toml:1: `build` must be a table, found an integer");
  CHECK(message(package + "[[lib]]\n") == "mud.toml:4: `lib` must be a table, found an array");
  CHECK(message("cmake = true\n" + package) ==
        "mud.toml:1: `cmake` must be a table, found a boolean");
}

TEST_CASE("manifest: unknown keys are errors, with a suggestion when one is close") {
  mud::Error error = parse_error("[package]\nnme = \"game\"\nversion = \"0.1.0\"\n");
  CHECK(error.message == "mud.toml:2: unknown key `nme` in [package]");
  CHECK(error.help == "did you mean `name`?");

  error = parse_error(package + "verison = 3\n");
  CHECK(error.message == "mud.toml:4: unknown key `verison` in [package]");
  CHECK(error.help == "did you mean `version`?");

  error = parse_error(package + "homepage = \"https://example.com\"\n");
  CHECK(error.message == "mud.toml:4: unknown key `homepage` in [package]");
  CHECK(error.help.empty());

  // The suggestion is for a known key within two edits, and for the nearest of those.
  CHECK(parse_error(package + "descripti = \"A game\"\n").help == "did you mean `description`?");
  CHECK(parse_error(package + "descript = \"A game\"\n").help.empty());
  CHECK(parse_error(package + "licnese = \"MIT\"\n").help == "did you mean `license`?");
  CHECK(parse_error(package + "cp = 20\n").help == "did you mean `cpp`?");
  CHECK(parse_error(package + "cc = 20\n").help == "did you mean `c`?");

  error = parse_error(package + "[build]\nwarnings_as_errors = true\n");
  CHECK(error.message == "mud.toml:5: unknown key `warnings_as_errors` in [build]");
  CHECK(error.help == "did you mean `warnings-as-errors`?");

  error = parse_error(package + "[lib]\nincludes = [\"include\"]\n");
  CHECK(error.message == "mud.toml:5: unknown key `includes` in [lib]");
  CHECK(error.help == "did you mean `include`?");

  error = parse_error(package + "[cmake]\nscirpt = \"build.cmake\"\n");
  CHECK(error.message == "mud.toml:5: unknown key `scirpt` in [cmake]");
  CHECK(error.help == "did you mean `script`?");

  error = parse_error(package + "[[bin]]\nname = \"tool\"\nmian = \"src/tool.cpp\"\n");
  CHECK(error.message == "mud.toml:6: unknown key `mian` in [[bin]]");
  CHECK(error.help == "did you mean `main`?");

  error = parse_error(package + "[[test]]\nname = \"t\"\nmain = \"t.cpp\"\nsource = []\n");
  CHECK(error.message == "mud.toml:7: unknown key `source` in [[test]]");
  CHECK(error.help == "did you mean `sources`?");

  // A sub-table where none is expected is an unknown key too.
  error = parse_error(package + "[package.metadata]\nx = 1\n");
  CHECK(error.message == "mud.toml:4: unknown key `metadata` in [package]");
}

TEST_CASE("manifest: a key of another table, or of another tool, is told what it is here") {
  const auto help = [](const std::string& rest) { return parse_error(package + rest).help; };
  const std::string bin = "[[bin]]\nname = \"a\"\nmain = \"a.cpp\"\n";
  const std::string test = "[[test]]\nname = \"a\"\nmain = \"a.cpp\"\n";
  CHECK(help("gui = true\n") == "`gui` is a key of a program: write it under its [[bin]]");
  CHECK(help("[build]\nfiles = [\"a\"]\n") == "`files` is a key of a program: write it under its [[bin]]");
  CHECK(help("icon = \"a.icns\"\n") == "`files` is a key of a program: write it under its [[bin]]");
  CHECK(help(bin + "icon = \"a.icns\"\n").find("an `.icns` file in `files`") != std::string::npos);
  CHECK(help(bin + "private-include = [\"x\"]\n").starts_with("did you mean `include`?"));
  CHECK(help("[lib]\nexclude = [\"x\"]\n").find("`!` in `sources`") == 0);
  CHECK(help("[lib]\ninclude-private = [\"x\"]\n") == "did you mean `private-include`?");
  CHECK(help(test + "arguments = [\"x\"]\n") == "did you mean `args`?");
  CHECK(help(test + "directory = \"x\"\n") == "did you mean `folder`?");
  CHECK(help(test + "command = [\"x\"]\n") == "did you mean `script`?");
  // A table for one system, and not a key that looks like it.
  CHECK(help(bin + "[bin.mac]\nfiles = [\"a\"]\n") == "did you mean `macos`?");
  CHECK(help("[build.win32]\ndefines = [\"A\"]\n").starts_with("a table for one system is called `windows`"));
  CHECK(help("[bin.macos]\nfiles = [\"a\"]\n") ==
        "[bin.macos] adds to the [[bin]] above it: write that one first");
  CHECK(help("[bin]\nname = \"a\"\n") == "write it as [[bin]]");
  CHECK(help("[dependencies]\nfiles = [\"a\"]\n") ==
        "a key belongs to the table that it is written under: is `files` one of a table further up?");
}

TEST_CASE("manifest: unknown tables are errors, with a suggestion when one is close") {
  mud::Error error = parse_error(package + "[dependancies]\n");
  CHECK(error.message == "mud.toml:4: unknown table [dependancies]");
  CHECK(error.help == "did you mean `dependencies`?");

  error = parse_error(package + "[dev_dependencies]\n");
  CHECK(error.message == "mud.toml:4: unknown table [dev_dependencies]");
  CHECK(error.help == "did you mean `dev-dependencies`?");

  error = parse_error(package + "[[bins]]\nname = \"tool\"\n");
  CHECK(error.message == "mud.toml:4: unknown table [bins]");
  CHECK(error.help == "did you mean `bin`?");

  error = parse_error(package + "[installers]\nformats = []\n");
  CHECK(error.message == "mud.toml:4: unknown table [installers]");
  CHECK(error.help.empty());

  // A key before the first table header belongs to no table.
  error = parse_error("name = \"game\"\n" + package);
  CHECK(error.message == "mud.toml:1: unknown key `name`");
}

TEST_CASE("manifest: invalid TOML is reported with its line") {
  CHECK(has(message("[package]\nname = \n"), "mud.toml:2: invalid TOML: "));
  CHECK(has(message("[package\n"), "mud.toml:1: invalid TOML: "));
  CHECK(has(message(package + "name = \"again\"\n"), "mud.toml:4: invalid TOML: "));
  CHECK(has(message(package + "\n[package]\n"), "mud.toml:5: invalid TOML: "));
  CHECK(has(message("[package]\nname = \"unterminated\n"), "invalid TOML: "));
  CHECK(has(message("\xff\xfe"), "invalid TOML: "));
}

TEST_CASE("manifest: the file name given is the one in the message") {
  auto result =
      mud::parse_manifest("[package]\nname = 1\nversion = \"0.1.0\"\n", "/work/game/mud.toml");
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().message ==
        "/work/game/mud.toml:2: `package.name` must be a string, found an integer");
  CHECK(result.error().exit_code == mud::exit_usage);
}

TEST_CASE("manifest: comments, key order and dotted keys do not matter") {
  const mud::Manifest m = parse_ok(R"(# a comment
package.version = "0.2.0"   # trailing comment
package.name = "game"
build.warnings = "all"
)");
  CHECK(m.name == "game");
  CHECK(m.version == "0.2.0");
  CHECK(m.warnings == mud::Warnings::all);
}

TEST_CASE("manifest: [build]") {
  const mud::Manifest m = parse_ok(package + R"(
[build]
defines = ["NAME", "NAME=VALUE", "_under=1", "EMPTY=", "TEXT=a b=c"]
warnings = "none"
warnings-as-errors = true
)");
  CHECK(m.defines ==
        std::vector<std::string>{"NAME", "NAME=VALUE", "_under=1", "EMPTY=", "TEXT=a b=c"});
  CHECK(m.warnings == mud::Warnings::none);
  CHECK(m.warnings_as_errors);

  CHECK(parse_ok(package + "[build]\nwarnings = \"default\"\n").warnings ==
        mud::Warnings::standard);
  CHECK(parse_ok(package + "[build]\nwarnings = \"all\"\n").warnings == mud::Warnings::all);
  CHECK_FALSE(parse_ok(package + "[build]\nwarnings-as-errors = false\n").warnings_as_errors);

  // An empty [build] changes nothing.
  const mud::Manifest empty = parse_ok(package + "[build]\n");
  CHECK(empty.defines.empty());
  CHECK(empty.warnings == mud::Warnings::standard);
  CHECK_FALSE(empty.msvc_static_runtime);

  CHECK(parse_ok(package + "[build]\nmsvc-runtime = \"static\"\n").msvc_static_runtime);
  CHECK_FALSE(parse_ok(package + "[build]\nmsvc-runtime = \"dll\"\n").msvc_static_runtime);
  CHECK_FALSE(empty.debug_dependencies);
  CHECK(parse_ok(package + "[build]\ndebug-dependencies = true\n").debug_dependencies);
}

TEST_CASE("manifest: [build] errors") {
  CHECK(
      message(package + "[build]\nwarnings = \"loud\"\n") ==
      "mud.toml:5: `build.warnings` must be one of \"none\", \"default\", \"all\", found \"loud\"");
  CHECK(message(package + "[build]\nwarnings = 3\n") ==
        "mud.toml:5: `build.warnings` must be a string, found an integer");
  CHECK(message(package + "[build]\nwarnings-as-errors = \"yes\"\n") ==
        "mud.toml:5: `build.warnings-as-errors` must be a boolean, found a string");
  CHECK(message(package + "[build]\nmsvc-runtime = \"MT\"\n") ==
        "mud.toml:5: `build.msvc-runtime` must be one of \"dll\", \"static\", found \"MT\"");
  CHECK(message(package + "[build]\ndefines = \"NAME\"\n") ==
        "mud.toml:5: `build.defines` must be an array of strings, found a string");
  CHECK(message(package + "[build]\ndefines = [1]\n") ==
        "mud.toml:5: `build.defines` must be an array of strings, found an integer");

  for (const char* define : {"", "=1", "1A", "A B", "A-B=1", "F(x)=1"}) {
    CAPTURE(define);
    const mud::Error error = parse_error(package + "[build]\ndefines = [\"" + define + "\"]\n");
    CHECK(has(error.message, "mud.toml:5: `build.defines` has an invalid definition"));
    CHECK(has(error.help, "NAME=VALUE"));
  }
}

TEST_CASE("manifest: `$<` in a definition is an error, because CMake would expand it") {
  for (const std::string table : {"build", "lib"}) {
    CAPTURE(table);
    for (const char* define : {"FOO=$<1:X>", "FOO=a$<b", "FOO=$<"}) {
      CAPTURE(define);
      const mud::Error error =
          parse_error(package + "[" + table + "]\ndefines = ['OK=1', '" + define + "']\n");
      CHECK(has(error.message, "mud.toml:5: `" + table + ".defines`"));
      CHECK(has(error.message, define));
      CHECK(has(error.message, "generator expression"));
    }
    // `$` alone, and `<` alone, are fine.
    const mud::Manifest m =
        parse_ok(package + "[" + table + "]\ndefines = ['A=$x', 'B=<y>', 'C=$ <']\n");
    CHECK((table == "build" ? m.defines : m.lib->defines) ==
          std::vector<std::string>{"A=$x", "B=<y>", "C=$ <"});
  }
}
