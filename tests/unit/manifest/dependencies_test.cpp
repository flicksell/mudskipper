// [dependencies] and [dev-dependencies].
#include "doctest/doctest.h"

#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

const std::string valid_rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
const std::string valid_sha =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

// A manifest with one entry on line 5 of [dependencies].
std::string with_dep(const std::string& entry) {
  return package + "[dependencies]\n" + entry + "\n";
}

mud::Dependency dep(const std::string& entry) {
  const mud::Manifest m = parse_ok(with_dep(entry));
  REQUIRE(m.dependencies.size() == 1);
  return m.dependencies[0];
}

} // namespace

TEST_CASE("manifest: index dependency string form and table form") {
  mud::Dependency d = dep(R"(fmt = "12")");
  CHECK(d.name == "fmt");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version == "12");
  CHECK(d.settings == mud::Settings{});

  d = dep(R"(zlib = "*")");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version.empty());

  d = dep(R"(boost = "1.87.0.1")");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version == "1.87.0.1");

  d = dep(R"(curl = { version = "8.20", options = { CURL_ENABLE_SSL = true } })");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version == "8.20");
  CHECK(d.settings.options == std::map<std::string, std::string>{{"CURL_ENABLE_SSL", "ON"}});

  d = dep(R"(empty = {})");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version.empty());

  d = dep(R"(any = { version = "*" })");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version.empty());

  d = dep(R"(only_settings = { cpp = 17 })");
  CHECK_FALSE(d.source.has_value());
  CHECK(d.version.empty());
  CHECK(d.settings.cpp == 17);
}

TEST_CASE("manifest: invalid index versions are rejected") {
  for (const char* bad : {"", "v1.0", "1.2.3.4.5", "1.2-", "1.2beta", ">=1.0", "1..2"}) {
    CAPTURE(bad);
    const mud::Error str_err = parse_error(with_dep(std::string("fmt = \"") + bad + "\""));
    CHECK(str_err.message ==
          std::string("mud.toml:5: `dependencies.fmt` is not a valid version: `") + bad + "`");
    CHECK(has(str_err.help, "\"*\""));

    const mud::Error tbl_err =
        parse_error(with_dep(std::string("fmt = { version = \"") + bad + "\" }"));
    CHECK(tbl_err.message ==
          std::string("mud.toml:5: `dependencies.fmt.version` is not a valid version: `") + bad +
              "`");
  }
  // A letter or a pre-release after the numbers, as libraries have them.
  CHECK(dep(R"(fmt = "1.1.1w")").version == "1.1.1w");
  CHECK(dep(R"(fmt = "1.2-beta")").version == "1.2-beta");
  CHECK(message(with_dep("fmt = { version = 12 }")) ==
        "mud.toml:5: `dependencies.fmt.version` must be a string, found an integer");
}

TEST_CASE("manifest: a git dependency with a tag, a rev, a branch or none") {
  mud::Dependency d = dep(R"(fmt = { git = "https://github.com/fmtlib/fmt", tag = "11.2.0" })");
  CHECK(d.name == "fmt");
  REQUIRE(d.source.has_value());
  REQUIRE(std::holds_alternative<mud::GitSource>(*d.source));
  CHECK(std::get<mud::GitSource>(*d.source).url == "https://github.com/fmtlib/fmt");
  CHECK(std::get<mud::GitSource>(*d.source).tag == "11.2.0");
  CHECK(std::get<mud::GitSource>(*d.source).rev.empty());
  CHECK(std::get<mud::GitSource>(*d.source).branch.empty());
  CHECK(d.version.empty());
  CHECK(d.settings == mud::Settings{});

  // Upper-case hex in rev is accepted and normalised to lower case.
  d = dep(R"(mylib = { git = "https://example.com/mylib.git", rev = "4F1C2AB3D05E6F7A8B9C0D1E2F3A4B5C6D7E8F90" })");
  REQUIRE(d.source.has_value());
  CHECK(std::get<mud::GitSource>(*d.source).tag.empty());
  CHECK(std::get<mud::GitSource>(*d.source).rev == valid_rev);
  CHECK(std::get<mud::GitSource>(*d.source).branch.empty());

  d = dep(R"(other = { git = "git@example.com:team/other.git", branch = "main" })");
  REQUIRE(d.source.has_value());
  CHECK(std::get<mud::GitSource>(*d.source).url == "git@example.com:team/other.git");
  CHECK(std::get<mud::GitSource>(*d.source).branch == "main");

  // No tag, rev or branch means the default branch.
  d = dep(R"(plain = { git = "https://example.com/plain.git" })");
  REQUIRE(d.source.has_value());
  CHECK(std::get<mud::GitSource>(*d.source).tag.empty());
  CHECK(std::get<mud::GitSource>(*d.source).rev.empty());
  CHECK(std::get<mud::GitSource>(*d.source).branch.empty());
}

TEST_CASE("manifest: a git dependency takes at most one of tag, rev, branch") {
  const std::string expected =
      "mud.toml:5: `dependencies.fmt` takes at most one of `tag`, `rev` or `branch`";
  CHECK(message(with_dep("fmt = { git = \"u\", tag = \"1\", rev = \"" + valid_rev + "\" }")) ==
        expected);
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = "1", branch = "main" })")) == expected);
  CHECK(message(with_dep("fmt = { git = \"u\", rev = \"" + valid_rev + "\", branch = \"main\" }")) ==
        expected);
  CHECK(message(with_dep("fmt = { git = \"u\", tag = \"1\", rev = \"" + valid_rev +
                         "\", branch = \"main\" }")) == expected);
}

TEST_CASE("manifest: rev must be 40 hexadecimal characters") {
  CHECK(message(with_dep(R"(a = { git = "u", rev = "4f1c2ab" })")) ==
        "mud.toml:5: `dependencies.a.rev` must be 40 hexadecimal characters: `4f1c2ab`");
  CHECK(message(with_dep("a = { git = \"u\", rev = \"" + valid_rev + "0\" }")) ==
        "mud.toml:5: `dependencies.a.rev` must be 40 hexadecimal characters: `" + valid_rev + "0`");
  CHECK(message(with_dep("a = { git = \"u\", rev = \"g" + valid_rev.substr(1) + "\" }")) ==
        "mud.toml:5: `dependencies.a.rev` must be 40 hexadecimal characters: `g" +
            valid_rev.substr(1) + "`");
}

TEST_CASE("manifest: a url dependency requires a 64-hex sha256") {
  const mud::Dependency d = dep(
      R"(zlib = { url = "https://zlib.net/zlib-1.3.1.tar.gz", sha256 = "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef" })");
  REQUIRE(d.source.has_value());
  REQUIRE(std::holds_alternative<mud::UrlSource>(*d.source));
  CHECK(std::get<mud::UrlSource>(*d.source).url == "https://zlib.net/zlib-1.3.1.tar.gz");
  CHECK(std::get<mud::UrlSource>(*d.source).sha256 == valid_sha);

  CHECK(message(with_dep(R"(zlib = { url = "https://zlib.net/zlib-1.3.1.tar.gz" })")) ==
        "mud.toml:5: `dependencies.zlib` has a `url` source, which requires `sha256`");
  CHECK(message(with_dep(R"(zlib = { url = "u", sha256 = "9a93b2b7" })")) ==
        "mud.toml:5: `dependencies.zlib.sha256` must be 64 hexadecimal characters: `9a93b2b7`");
  CHECK(message(with_dep("zlib = { url = \"u\", sha256 = \"z" + valid_sha.substr(1) + "\" }")) ==
        "mud.toml:5: `dependencies.zlib.sha256` must be 64 hexadecimal characters: `z" +
            valid_sha.substr(1) + "`");
}

TEST_CASE("manifest: source combinations and mismatched source keys are rejected") {
  CHECK(message(with_dep("fmt = { git = \"u\", url = \"v\", sha256 = \"" + valid_sha + "\" }")) ==
        "mud.toml:5: `dependencies.fmt` takes only one of `git`, `url`, `path` and `from-machine`");
  CHECK(message(with_dep(R"(fmt = { git = "u", version = "12" })")) ==
        "mud.toml:5: `dependencies.fmt.version` cannot be used with `git`");
  CHECK(message(with_dep("fmt = { url = \"u\", sha256 = \"" + valid_sha +
                         "\", version = \"12\" }")) ==
        "mud.toml:5: `dependencies.fmt.version` cannot be used with `url`");
  CHECK(message(with_dep(R"(a = { tag = "1" })")) ==
        "mud.toml:5: `dependencies.a.tag` needs a `git` source");
  CHECK(message(with_dep("a = { rev = \"" + valid_rev + "\" }")) ==
        "mud.toml:5: `dependencies.a.rev` needs a `git` source");
  CHECK(message(with_dep("a = { url = \"u\", sha256 = \"" + valid_sha +
                         "\", branch = \"main\" }")) ==
        "mud.toml:5: `dependencies.a.branch` needs a `git` source");
  CHECK(message(with_dep("a = { git = \"u\", sha256 = \"" + valid_sha + "\" }")) ==
        "mud.toml:5: `dependencies.a.sha256` needs a `url` source");
  CHECK(message(with_dep("a = { version = \"1\", sha256 = \"" + valid_sha + "\" }")) ==
        "mud.toml:5: `dependencies.a.sha256` needs a `url` source");
}

TEST_CASE("manifest: source values must not be empty") {
  CHECK(message(with_dep(R"(a = { git = "" })")) ==
        "mud.toml:5: `dependencies.a.git` must not be empty");
  CHECK(message(with_dep(R"(a = { git = "u", tag = "" })")) ==
        "mud.toml:5: `dependencies.a.tag` must not be empty");
  CHECK(message(with_dep(R"(a = { git = "u", rev = "" })")) ==
        "mud.toml:5: `dependencies.a.rev` must not be empty");
  CHECK(message(with_dep(R"(a = { git = "u", branch = "" })")) ==
        "mud.toml:5: `dependencies.a.branch` must not be empty");
  CHECK(message(with_dep("a = { url = \"\", sha256 = \"" + valid_sha + "\" }")) ==
        "mud.toml:5: `dependencies.a.url` must not be empty");
  CHECK(message(with_dep(R"(a = { url = "u", sha256 = "" })")) ==
        "mud.toml:5: `dependencies.a.sha256` must not be empty");
}

TEST_CASE("manifest: options, targets and cpp are valid with any source") {
  const std::vector<std::string> forms = {
      R"(version = "12")",
      R"(git = "u", tag = "1")",
      "url = \"u\", sha256 = \"" + valid_sha + "\"",
  };
  for (const std::string& source : forms) {
    CAPTURE(source);
    const mud::Dependency d =
        dep("fmt = { " + source +
            R"(, options = { FMT_DOC = false, FMT_TEST = true, FMT_MODE = "fast", FMT_LEVEL = 3 })"
            R"(, targets = ["fmt::fmt", "fmt::fmt-header-only"], cpp = 17 })");
    CHECK(d.settings.options ==
          std::map<std::string, std::string>{{"FMT_DOC", "OFF"},
                                             {"FMT_LEVEL", "3"},
                                             {"FMT_MODE", "fast"},
                                             {"FMT_TEST", "ON"}});
    CHECK(d.settings.targets == std::vector<std::string>{"fmt::fmt", "fmt::fmt-header-only"});
    CHECK(d.settings.cpp == 17);
  }
}

TEST_CASE("manifest: options, targets and cpp errors") {
  CHECK(
      message(with_dep(R"(a = { options = { RATIO = 0.5 } })")) ==
      "mud.toml:5: `dependencies.a.options.RATIO` must be a string, a boolean, an integer or "
      "`{ unset = true }`, found a float");
  CHECK(message(with_dep(R"(a = { options = ["X=1"] })")) ==
        "mud.toml:5: `dependencies.a.options` must be a table, found an array");
  CHECK(message(with_dep(R"(a = { targets = "a::a" })")) ==
        "mud.toml:5: `dependencies.a.targets` must be an array of strings, found a string");
  CHECK(message(with_dep(R"(a = { targets = [1] })")) ==
        "mud.toml:5: `dependencies.a.targets` must be an array of strings, found an integer");
  CHECK(message(with_dep(R"(a = { targets = [""] })")) ==
        "mud.toml:5: `dependencies.a.targets` must not contain an empty name");
  CHECK(message(with_dep(R"(a = { targets = ["a::$<1:x>"] })")) ==
        "mud.toml:5: `dependencies.a.targets` contains `$<`, which CMake would read as a "
        "generator expression: `a::$<1:x>`");
  for (const char* bad : {"$x", "<y>", "a b", "a)\\nmsg()", "../a", "a:b", "::a", "a::", "a:::b",
                          "a::::b", "a::-b", ".a", "-a", "a;b"}) {
    CAPTURE(bad);
    const mud::Error err =
        parse_error(with_dep(std::string("a = { targets = [\"") + bad + "\"] }"));
    CHECK(has(err.message, "`dependencies.a.targets` has an invalid target name"));
    CHECK_FALSE(err.help.empty());
  }
  CHECK(dep(R"(a = { targets = ["fmt::fmt", "PCRE2::8BIT", "a::b::c", "_a::_b", "libzmq-static"] })")
            .settings.targets ==
        std::vector<std::string>{"fmt::fmt", "PCRE2::8BIT", "a::b::c", "_a::_b", "libzmq-static"});
  CHECK(message(with_dep(R"(a = { cpp = 18 })")) ==
        "mud.toml:5: `dependencies.a.cpp` must be one of 11, 14, 17, 20, 23, 26, found 18");
  CHECK(message(with_dep(R"(a = { cpp = "17" })")) ==
        "mud.toml:5: `dependencies.a.cpp` must be an integer, found a string");
}

TEST_CASE("manifest: reserved dependency option names are rejected") {
  for (const char* name :
       {"CMAKE_INSTALL_PREFIX", "CMAKE_TOOLCHAIN_FILE", "CMAKE_BUILD_TYPE", "CMAKE_PREFIX_PATH",
        "CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_MAKE_PROGRAM", "MUD_HOOK_DIR",
        "FETCHCONTENT_SOURCE_DIR_IMGUI"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(with_dep(std::string("a = { options = { ") + name + " = \"x\" } }"));
    CHECK(has(error.message, std::string("mud.toml:5: `dependencies.a.options.") + name +
                                 "` is reserved"));
    CHECK_FALSE(error.help.empty());
  }
  // Default options that mud passes (such as BUILD_SHARED_LIBS) may still be overridden.
  CHECK(dep(R"(a = { options = { BUILD_SHARED_LIBS = false, BUILD_TESTING = true } })")
            .settings.options.at("BUILD_SHARED_LIBS") == "OFF");
}

TEST_CASE("manifest: dependency option name pattern") {
  for (const char* name : {"A", "_", "FMT_DOC", "fmt-opt", "fmt.opt", "A1_b.c-2"}) {
    CAPTURE(name);
    const mud::Dependency d =
        dep(std::string("a = { options = { \"") + name + "\" = true } }");
    CHECK(d.settings.options.at(name) == "ON");
  }
  for (const char* name : {"", "1A", ".A", "-A", "A=B", "A B", "A:B", "A*B"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(with_dep(std::string("a = { options = { \"") + name + "\" = 1 } }"));
    CHECK(error.message == std::string("mud.toml:5: invalid option name `") + name +
                               "` in [dependencies.a.options]");
    CHECK(has(error.help, "letter or `_`"));
  }
  CHECK(message(package + "[dev-dependencies.doctest]\n\n"
                          "[dev-dependencies.doctest.options]\n\"BAD KEY\" = true\n") ==
        "mud.toml:7: invalid option name `BAD KEY` in [dev-dependencies.doctest.options]");
}

TEST_CASE("manifest: subdir, find, module-only, aliases, find-variables and vendor settings") {
  const mud::Manifest m = parse_ok(package + R"(
[dependencies.libpng]
subdir = "build/cmake"
find = ["PNG"]
module-only = ["PNG", "libpng"]
aliases = { png = "PNG::PNG", "PNG::png_static" = "PNG::PNG" }
find-variables = { PNG_USE_STATIC = true, PNG_LEVEL = 2, PNG_FLAVOUR = "std" }

[dependencies.libpng.vendor.imgui]
git = "https://github.com/ocornut/imgui"
rev = "4F1C2AB3D05E6F7A8B9C0D1E2F3A4B5C6D7E8F90"

[dependencies.libpng.vendor.stb]
url = "https://example.com/stb.tar.gz"
sha256 = "0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef"
)");
  REQUIRE(m.dependencies.size() == 1);
  const mud::Settings& s = m.dependencies[0].settings;
  CHECK(s.subdir == "build/cmake");
  CHECK(s.find == std::vector<std::string>{"PNG"});
  CHECK(s.module_only == std::vector<std::string>{"PNG", "libpng"});
  CHECK(s.aliases == std::map<std::string, std::string>{{"PNG::png_static", "PNG::PNG"},
                                                        {"png", "PNG::PNG"}});
  CHECK(s.find_variables == std::map<std::string, std::string>{{"PNG_FLAVOUR", "std"},
                                                               {"PNG_LEVEL", "2"},
                                                               {"PNG_USE_STATIC", "ON"}});
  REQUIRE(s.vendor.size() == 2);
  const mud::Pin& imgui = s.vendor.at("imgui");
  CHECK(imgui.kind == mud::Pin::Kind::git);
  CHECK(imgui.url == "https://github.com/ocornut/imgui");
  CHECK(imgui.ref_kind == "rev");
  CHECK(imgui.ref == valid_rev);
  CHECK(imgui.commit == valid_rev);
  const mud::Pin& stb = s.vendor.at("stb");
  CHECK(stb.kind == mud::Pin::Kind::url);
  CHECK(stb.url == "https://example.com/stb.tar.gz");
  CHECK(stb.sha256 == valid_sha);

  // Empty subdir sets nothing.
  CHECK(dep(R"(a = { subdir = "" })").settings.subdir.empty());
}

TEST_CASE("manifest: the components setting") {
  CHECK(dep(R"(sfml = { components = ["Window", "System"] })").settings.components ==
        std::vector<std::string>{"Window", "System"});
  CHECK(message(with_dep(R"(a = { components = ["two words"] })")) ==
        "mud.toml:5: `dependencies.a.components` has an invalid component name: `two words`");
  CHECK(message(with_dep(R"(a = { components = "Window" })")).find("must be an array of strings") !=
        std::string::npos);
}

TEST_CASE("manifest: subdir, find, module-only, aliases and find-variables errors") {
  CHECK(message(with_dep(R"(a = { subdir = "../cmake" })")) ==
        "mud.toml:5: `dependencies.a.subdir` must not contain `..`: `../cmake`");
  CHECK(message(with_dep(R"(a = { subdir = "build/../cmake" })")) ==
        "mud.toml:5: `dependencies.a.subdir` must not contain `..`: `build/../cmake`");
  CHECK(message(with_dep(R"(a = { subdir = "/abs/cmake" })")) ==
        "mud.toml:5: `dependencies.a.subdir` must be relative to the source root: `/abs/cmake`");
  CHECK(message(with_dep(R"(a = { subdir = 'build\cmake' })")) ==
        "mud.toml:5: `dependencies.a.subdir` must use `/` as the separator: `build\\cmake`");
  CHECK(message(with_dep(R"(a = { subdir = "a$<1:x>" })")) ==
        "mud.toml:5: `dependencies.a.subdir` contains `$<`, which CMake would read as a generator "
        "expression: `a$<1:x>`");
  // One spelling for each folder, as in the index: no `.` or empty part to tidy away.
  for (const char* subdir : {"./build/cmake", "build/cmake/", "build//cmake", "."}) {
    CAPTURE(subdir);
    CHECK(message(with_dep("a = { subdir = \"" + std::string(subdir) + "\" }")) ==
          "mud.toml:5: `dependencies.a.subdir` must not have an empty or `.` part: `" +
              std::string(subdir) + "`");
  }
  CHECK(message(with_dep("a = { subdir = 1 }")) ==
        "mud.toml:5: `dependencies.a.subdir` must be a string, found an integer");

  CHECK(message(with_dep(R"(a = { find = [""] })")) ==
        "mud.toml:5: `dependencies.a.find` must not contain an empty name");
  CHECK(message(with_dep(R"(a = { find = "Foo" })")) ==
        "mud.toml:5: `dependencies.a.find` must be an array of strings, found a string");
  for (const char* bad :
       {"a)\\nmessage(FATAL_ERROR x)", "../escape", "foo bar", "foo;bar", "foo::bar", ".foo",
        "-foo", "+foo", "$<1:x>"}) {
    CAPTURE(bad);
    const mud::Error find_err =
        parse_error(with_dep(std::string("a = { find = [\"") + bad + "\"] }"));
    CHECK(has(find_err.message, "`dependencies.a.find` has an invalid CMake package name"));
    CHECK_FALSE(find_err.help.empty());

    const mud::Error mod_bad =
        parse_error(with_dep(std::string("a = { module-only = [\"") + bad + "\"] }"));
    CHECK(has(mod_bad.message, "`dependencies.a.module-only` has an invalid CMake package name"));
    CHECK_FALSE(mod_bad.help.empty());
  }
  CHECK(dep(R"(a = { find = ["PNG", "glfw3", "unofficial-brotli", "_Pkg", "3d+lib.1"] })")
            .settings.find ==
        std::vector<std::string>{"PNG", "glfw3", "unofficial-brotli", "_Pkg", "3d+lib.1"});

  const mud::Error mod_err =
      parse_error(with_dep(R"(zlib = { find = ["ZLIB"], module-only = ["PNG"] })"));
  CHECK(mod_err.message ==
        "mud.toml:5: `dependencies.zlib.module-only` names `PNG`, which is not `zlib` or in `find`");
  CHECK(has(mod_err.help, "find"));
  CHECK(message(with_dep(R"(zlib = { git = "u", module-only = ["PNG"] })")) ==
        "mud.toml:5: `dependencies.zlib.module-only` names `PNG`, which is not `zlib` or in `find`");
  CHECK(message(with_dep(R"(a = { module-only = [""] })")) ==
        "mud.toml:5: `dependencies.a.module-only` must not contain an empty name");

  CHECK(message(with_dep(R"(a = { aliases = { "" = "a::a" } })")) ==
        "mud.toml:5: alias name must not be empty in [dependencies.a.aliases]");
  CHECK(message(with_dep(R"(a = { aliases = { "$<1:x>" = "a::a" } })")) ==
        "mud.toml:5: `dependencies.a.aliases.$<1:x>` contains `$<`, which CMake would read as a "
        "generator expression");
  CHECK(message(with_dep(R"(a = { aliases = { foo = "" } })")) ==
        "mud.toml:5: `dependencies.a.aliases.foo` must not be empty");
  CHECK(message(with_dep(R"(a = { aliases = { foo = "$<1:x>" } })")) ==
        "mud.toml:5: `dependencies.a.aliases.foo` contains `$<`, which CMake would read as a "
        "generator expression: `$<1:x>`");
  CHECK(message(with_dep(R"(a = { aliases = { foo = 1 } })")) ==
        "mud.toml:5: `dependencies.a.aliases.foo` must be a string, found an integer");
  for (const char* bad :
       {"foo bar", "foo)\\nmsg()", "../foo", "foo:bar", "::foo", "foo::", "foo:::bar", ".foo",
        "-foo", "foo;bar"}) {
    CAPTURE(bad);
    const mud::Error key_err =
        parse_error(with_dep(std::string("a = { aliases = { \"") + bad + "\" = \"a::a\" } }"));
    CHECK(has(key_err.message, "invalid alias name"));
    CHECK(has(key_err.message, "[dependencies.a.aliases]"));
    CHECK_FALSE(key_err.help.empty());

    const mud::Error val_err =
        parse_error(with_dep(std::string("a = { aliases = { foo = \"") + bad + "\" } }"));
    CHECK(has(val_err.message, "`dependencies.a.aliases.foo` has an invalid target name"));
    CHECK_FALSE(val_err.help.empty());
  }

  CHECK(message(with_dep(R"(a = { find-variables = { "BAD KEY" = true } })")) ==
        "mud.toml:5: invalid variable name `BAD KEY` in [dependencies.a.find-variables]");
  CHECK(message(with_dep(R"(a = { find-variables = { X = 1.5 } })")) ==
        "mud.toml:5: `dependencies.a.find-variables.X` must be a string, a boolean or an integer, "
        "found a float");
  for (const char* name :
       {"MUD_SYSTEM_ALLOWLIST", "MUD_HOOK_DIR", "MUD_PACKAGES", "CMAKE_IGNORE_PREFIX_PATH",
        "CMAKE_IGNORE_PATH", "CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH", "CMAKE_FIND_ROOT_PATH",
        "CMAKE_PREFIX_PATH", "CMAKE_MODULE_PATH", "CMAKE_SYSTEM_PREFIX_PATH",
        "CMAKE_TOOLCHAIN_FILE", "CMAKE_PROJECT_TOP_LEVEL_INCLUDES", "CMAKE_PROJECT_INCLUDE"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(with_dep(std::string("a = { find-variables = { ") + name + " = \"x\" } }"));
    CHECK(has(error.message,
              std::string("mud.toml:5: `dependencies.a.find-variables.") + name + "` is reserved"));
    CHECK_FALSE(error.help.empty());
  }
}

TEST_CASE("manifest: vendor errors") {
  CHECK(message(with_dep(R"(a = { vendor = { imgui = { git = "u" } } })")) ==
        "mud.toml:5: `dependencies.a.vendor.imgui` has a `git` source, which requires `rev`");
  CHECK(message(with_dep(R"(a = { vendor = { imgui = { git = "u", rev = "short" } } })")) ==
        "mud.toml:5: `dependencies.a.vendor.imgui.rev` must be 40 hexadecimal characters: `short`");
  CHECK(message(with_dep(R"(a = { vendor = { stb = { url = "u" } } })")) ==
        "mud.toml:5: `dependencies.a.vendor.stb` has a `url` source, which requires `sha256`");
  CHECK(message(with_dep(R"(a = { vendor = { stb = { url = "u", sha256 = "short" } } })")) ==
        "mud.toml:5: `dependencies.a.vendor.stb.sha256` must be 64 hexadecimal characters: "
        "`short`");
  CHECK(message(with_dep("a = { vendor = { x = { git = \"u\", rev = \"" + valid_rev +
                         "\", url = \"v\", sha256 = \"" + valid_sha + "\" } } }")) ==
        "mud.toml:5: `dependencies.a.vendor.x` needs exactly one of `git` or `url`");
  CHECK(message(with_dep(R"(a = { vendor = { x = {} } })")) ==
        "mud.toml:5: `dependencies.a.vendor.x` needs exactly one of `git` or `url`");
  CHECK(message(with_dep(R"(a = { vendor = { x = { git = "u", tag = "v1" } } })")) ==
        "mud.toml:5: unknown key `tag` in [dependencies.a.vendor.x]");
  for (const char* bad : {"ImGui", "_imgui", "bad key", ".", "..", ".foo", "-foo", "+foo"}) {
    CAPTURE(bad);
    CHECK(message(with_dep("a = { vendor = { \"" + std::string(bad) + "\" = { git = \"u\", rev = \"" +
                           valid_rev + "\" } } }")) ==
          "mud.toml:5: invalid vendor name `" + std::string(bad) + "` in [dependencies.a.vendor]");
  }
  CHECK(message(with_dep(R"(a = { vendor = { x = "u" } })")) ==
        "mud.toml:5: `dependencies.a.vendor.x` must be a table, found a string");
}

TEST_CASE("manifest: module-only matches ignoring case and defers index overrides without find") {
  // Own name matched case-insensitively with a git source.
  const mud::Dependency z = dep(R"(zlib = { git = "https://example.com/zlib.git", module-only = ["ZLIB"] })");
  CHECK(z.settings.module_only == std::vector<std::string>{"ZLIB"});

  // `find` entry matched case-insensitively.
  const mud::Dependency f =
      dep(R"(myz = { git = "https://example.com/zlib.git", find = ["ZLibPkg"], module-only = ["zlibpkg"] })");
  CHECK(f.settings.module_only == std::vector<std::string>{"zlibpkg"});

  // Index override with no source and no `find`: membership is checked after merging with index.
  CHECK(dep(R"(libpng = { module-only = ["PNG"] })").settings.module_only ==
        std::vector<std::string>{"PNG"});
  CHECK(dep(R"(libpng = { version = "1.6", module-only = ["PNG"] })").settings.module_only ==
        std::vector<std::string>{"PNG"});
  CHECK(dep(R"(libpng = { find = [], module-only = ["PNG"] })").settings.module_only ==
        std::vector<std::string>{"PNG"});

  // Invalid package name is still rejected on an index override.
  CHECK(has(message(with_dep(R"(libpng = { module-only = ["bad name"] })")),
            "invalid CMake package name"));
}

TEST_CASE("manifest: two dependencies cannot claim the same CMake package name") {
  CHECK(message(package + "[dependencies]\na = { find = [\"Foo\"] }\nb = { find = [\"foo\"] }\n") ==
        "mud.toml:6: dependencies `a` and `b` both claim CMake package name `foo`");
  CHECK(message(package + "[dependencies]\nfoo = \"1\"\nbar = { find = [\"FOO\"] }\n") ==
        "mud.toml:5: dependencies `bar` and `foo` both claim CMake package name `foo`");
  CHECK(message(package + "[dependencies]\na = { find = [\"Foo\"] }\n[dev-dependencies]\n"
                          "b = { find = [\"FOO\"] }\n") ==
        "mud.toml:7: dependencies `a` and `b` both claim CMake package name `FOO`");
  // One dependency repeating its own name in `find` with another case is not a collision.
  const mud::Manifest m = parse_ok(package + "[dependencies]\nfmt = { find = [\"FMT\"] }\n");
  CHECK(m.dependencies.size() == 1);
}

TEST_CASE("manifest: dependency type errors") {
  CHECK(message(with_dep("fmt = 11")) ==
        "mud.toml:5: `dependencies.fmt` must be a string or a table, found an integer");
  CHECK(parse_error(with_dep("fmt = 11.2")).help == "write the version in quotes, as in fmt = \"12.2.1\"");
  CHECK(message(with_dep("fmt = true")) ==
        "mud.toml:5: `dependencies.fmt` must be a string or a table, found a boolean");
  CHECK(message(with_dep(R"(fmt = ["https://example.com/fmt"])")) ==
        "mud.toml:5: `dependencies.fmt` must be a string or a table, found an array");
  CHECK(message(with_dep("fmt = { git = 1 }")) ==
        "mud.toml:5: `dependencies.fmt.git` must be a string, found an integer");
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = 11 })")) ==
        "mud.toml:5: `dependencies.fmt.tag` must be a string, found an integer");
  CHECK(message(with_dep(R"(fmt = { url = "u", sha256 = 0 })")) ==
        "mud.toml:5: `dependencies.fmt.sha256` must be a string, found an integer");
  CHECK(message("dependencies = \"fmt\"\n" + package) ==
        "mud.toml:1: `dependencies` must be a table, found a string");
  CHECK(message(package + "[[dev-dependencies]]\n") ==
        "mud.toml:4: `dev-dependencies` must be a table, found an array");
}

TEST_CASE("manifest: dependency name pattern") {
  for (const char* name : {"fmt", "7zip", "a", "0", "a.b+c-d_e", "lib++", "nlohmann_json"}) {
    CAPTURE(name);
    CHECK(dep(std::string("\"") + name + "\" = \"1\"").name == name);
  }
  for (const char* name : {"", "Fmt", "fMT", "_x", ".x", "-x", "+x", "a b", "a/b", "a:b"}) {
    CAPTURE(name);
    const mud::Error error = parse_error(with_dep(std::string("\"") + name + "\" = \"1\""));
    CHECK(error.message ==
          std::string("mud.toml:5: invalid dependency name `") + name + "` in [dependencies]");
    CHECK(has(error.help, "lower-case letter or a digit"));
  }
  CHECK(message(package + "[dev-dependencies]\nCatch2 = \"3\"\n") ==
        "mud.toml:5: invalid dependency name `Catch2` in [dev-dependencies]");
}

TEST_CASE("manifest: unknown dependency keys are errors, with a suggestion when one is close") {
  mud::Error error = parse_error(with_dep(R"(fmt = { git = "u", tga = "11.2.0" })"));
  CHECK(error.message == "mud.toml:5: unknown key `tga` in [dependencies.fmt]");
  CHECK(error.help == "did you mean `tag`?");

  error = parse_error(with_dep(R"(fmt = { git = "u", extra = "11" })"));
  CHECK(error.message == "mud.toml:5: unknown key `extra` in [dependencies.fmt]");
  CHECK(error.help.empty());

  error = parse_error(with_dep(R"(zlib = { url = "u", sha265 = "s" })"));
  CHECK(error.message == "mud.toml:5: unknown key `sha265` in [dependencies.zlib]");
  CHECK(error.help == "did you mean `sha256`?");
}

TEST_CASE("manifest: a path dependency") {
  mud::Dependency d = dep(R"(local = { path = "../local" })");
  REQUIRE(d.source.has_value());
  CHECK(std::get<mud::PathSource>(*d.source).path == "../local");
  CHECK(d.version.empty());

  // Absolute, and with settings: any folder a recipe or a CMake build describes.
  d = dep(R"(abs = { path = "/opt/src/abs", subdir = "lib", options = { X = true } })");
  CHECK(std::get<mud::PathSource>(*d.source).path == "/opt/src/abs");
  CHECK(d.settings.subdir == "lib");

  // In every table.
  const mud::Manifest m = parse_ok(package + "[dev-dependencies]\nd = { path = \"d\" }\n"
                                             "[overrides]\no = { path = \"../o\" }\n");
  CHECK(std::get<mud::PathSource>(*m.dev_dependencies[0].source).path == "d");
  CHECK(std::get<mud::PathSource>(*m.overrides[0].source).path == "../o");
}

TEST_CASE("manifest: path dependency errors") {
  CHECK(message(with_dep(R"(a = { path = "" })")) ==
        "mud.toml:5: `dependencies.a.path` must not be empty");
  CHECK(message(with_dep(R"(a = { path = "..\\a" })")) ==
        "mud.toml:5: `dependencies.a.path` must use `/` as the separator: `..\\a`");
  CHECK(message(with_dep(R"(a = { path = "$<x>" })")) ==
        "mud.toml:5: `dependencies.a.path` contains `$<`, which CMake would read as a generator "
        "expression: `$<x>`");
  CHECK(message(with_dep(R"(a = { path = "a", git = "u" })")) ==
        "mud.toml:5: `dependencies.a` takes only one of `git`, `url`, `path` and `from-machine`");
  CHECK(message(with_dep(R"(a = { path = "a", version = "1" })")) ==
        "mud.toml:5: `dependencies.a.version` cannot be used with `path`");
  CHECK(message(with_dep(R"(a = { path = "a", tag = "v1" })")) ==
        "mud.toml:5: `dependencies.a.tag` needs a `git` source");
  CHECK(message(with_dep(R"(a = { path = 3 })")).starts_with(
      "mud.toml:5: `dependencies.a.path` must be a string"));
}

TEST_CASE("manifest: reserved dependency keys are rejected as not supported yet") {
  CHECK(message(with_dep(R"(fmt = { git = "u", features = ["std"] })")) ==
        "mud.toml:5: `dependencies.fmt.features` is not supported yet");
  CHECK(message(with_dep(R"(fmt = { git = "u", default-features = false })")) ==
        "mud.toml:5: `dependencies.fmt.default-features` is not supported yet");
}

TEST_CASE("manifest: dependencies are sorted by name") {
  const mud::Manifest m = parse_ok(package + R"(
[dependencies]
zlib = "1.3"
fmt = "12"
"7zip" = "*"
mylib = { git = "https://example.com/mylib.git" }

[dev-dependencies]
doctest = "2.4"
catch2 = "3"
)");
  REQUIRE(m.dependencies.size() == 4);
  CHECK(m.dependencies[0].name == "7zip");
  CHECK(m.dependencies[1].name == "fmt");
  CHECK(m.dependencies[2].name == "mylib");
  CHECK(m.dependencies[3].name == "zlib");
  REQUIRE(m.dev_dependencies.size() == 2);
  CHECK(m.dev_dependencies[0].name == "catch2");
  CHECK(m.dev_dependencies[1].name == "doctest");
}

TEST_CASE("manifest: a dependency may be written as its own table") {
  const mud::Manifest m = parse_ok(package + R"(
[dependencies.fmt]
git = "https://github.com/fmtlib/fmt"
tag = "11.2.0"

[dependencies.fmt.options]
FMT_INSTALL = true

[dev-dependencies.doctest]
url = "https://example.com/doctest.tar.gz"
sha256 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
)");
  REQUIRE(m.dependencies.size() == 1);
  REQUIRE(m.dependencies[0].source.has_value());
  CHECK(std::get<mud::GitSource>(*m.dependencies[0].source).tag == "11.2.0");
  CHECK(m.dependencies[0].settings.options.at("FMT_INSTALL") == "ON");
  REQUIRE(m.dev_dependencies.size() == 1);
  REQUIRE(m.dev_dependencies[0].source.has_value());
  CHECK(std::get<mud::UrlSource>(*m.dev_dependencies[0].source).sha256 == valid_sha);

  // Errors inside it carry their own line.
  CHECK(message(package + "[dependencies.fmt]\ngit = \"u\"\n\nrev = 7\n") ==
        "mud.toml:7: `dependencies.fmt.rev` must be a string, found an integer");
}

TEST_CASE("manifest: empty dependency tables are fine") {
  const mud::Manifest m = parse_ok(package + "[dependencies]\n[dev-dependencies]\n");
  CHECK(m.dependencies.empty());
  CHECK(m.dev_dependencies.empty());
}

TEST_CASE("manifest: a name cannot be in both dependency tables") {
  const mud::Error error = parse_error(package + R"(
[dependencies]
fmt = "12"
[dev-dependencies]
doctest = "2"
fmt = "12"
)");
  CHECK(error.message ==
        "mud.toml:9: dependency `fmt` is in both [dependencies] and [dev-dependencies]");
  CHECK(has(error.help, "[dependencies]"));
}

TEST_CASE("manifest: trim is a boolean, not set unless written") {
  CHECK(dep(R"(fmt = { git = "https://github.com/fmtlib/fmt", trim = false })").settings.trim ==
        false);
  CHECK(dep(R"(fmt = { git = "https://github.com/fmtlib/fmt", trim = true })").settings.trim ==
        true);
  CHECK_FALSE(dep(R"(fmt = { git = "https://github.com/fmtlib/fmt" })").settings.trim);
  CHECK(has(message(with_dep(R"(fmt = { git = "https://github.com/fmtlib/fmt", trim = "no" })")),
            "`dependencies.fmt.trim` must be a boolean"));
}

TEST_CASE("manifest: submodules is true or a sorted list of paths, never with a url source") {
  mud::Dependency d =
      dep(R"(grpc = { submodules = ["third_party/xds", "third_party/grpc-proto"] })");
  CHECK(d.settings.submodules.paths ==
        std::vector<std::string>{"third_party/grpc-proto", "third_party/xds"});
  d = dep(R"(mylib = { git = "https://example.com/mylib.git", submodules = true })");
  CHECK(d.settings.submodules.all);

  CHECK(has(message(with_dep(R"(grpc = { submodules = false })")),
            "`dependencies.grpc.submodules` must be `true` or an array of paths"));
  CHECK(has(message(with_dep(R"(grpc = { submodules = 1 })")),
            "`dependencies.grpc.submodules` must be `true` or an array of strings"));
  CHECK(has(message(with_dep(R"(grpc = { submodules = ["/abs"] })")),
            "`dependencies.grpc.submodules` path must be relative"));
  CHECK(has(message(with_dep("arch = { url = \"https://example.com/a.tar.gz\", sha256 = \"" +
                             valid_sha + "\", submodules = true }")),
            "`dependencies.arch.submodules` needs a `git` source"));
}

// ------------------------------------------------------------------- settings by system

namespace {

mud::Dependency dep_on(const std::string& text, std::string_view system) {
  auto result = mud::parse_manifest(text, "mud.toml", system);
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  REQUIRE(result->dependencies.size() == 1);
  return result->dependencies.front();
}

} // namespace

TEST_CASE("manifest: a dependency's system tables are laid over its own settings there only") {
  const std::string text = package + R"(
[dependencies.curl]
version = "8"
options = { CURL_USE_OPENSSL = true, CMAKE_CXX_FLAGS = "-Wall" }
cpp = 17

[dependencies.curl.windows]
options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true, CMAKE_CXX_FLAGS = { unset = true } }
cpp = 20
targets = ["CURL::libcurl"]

[dependencies.curl.macos]
find-variables = { CURL_STATIC = true }
)";
  const mud::Dependency windows = dep_on(text, "windows");
  CHECK(windows.version == "8");
  CHECK(windows.settings.options == std::map<std::string, std::string>{
                                        {"CURL_USE_OPENSSL", "OFF"}, {"CURL_USE_SCHANNEL", "ON"}});
  // Kept, so that laid over the index entry it removes the index's flag too.
  CHECK(windows.settings.unset_options == std::set<std::string>{"CMAKE_CXX_FLAGS"});
  CHECK(windows.settings.cpp == 20);
  CHECK(windows.settings.targets == std::vector<std::string>{"CURL::libcurl"});

  const mud::Dependency on_linux = dep_on(text, "linux");
  CHECK(on_linux.settings.options == std::map<std::string, std::string>{
                                         {"CMAKE_CXX_FLAGS", "-Wall"}, {"CURL_USE_OPENSSL", "ON"}});
  CHECK(on_linux.settings.unset_options.empty());
  CHECK(on_linux.settings.cpp == 17);
  CHECK(on_linux.settings.targets.empty());
  CHECK(dep_on(text, "macos").settings.find_variables ==
        std::map<std::string, std::string>{{"CURL_STATIC", "ON"}});

  // The unset form is valid at the top of an entry too: it removes the index's option.
  const mud::Dependency top_unset =
      dep_on(package + "[dependencies]\ntrantor = { options = { CMAKE_CXX_FLAGS = { unset = true } } }\n",
             "linux");
  CHECK(top_unset.settings.options.empty());
  CHECK(top_unset.settings.unset_options == std::set<std::string>{"CMAKE_CXX_FLAGS"});

  // Overrides take the same form.
  const auto overrides =
      mud::parse_manifest(package + "[overrides.zlib.windows]\noptions = { Z = 1 }\n", "mud.toml",
                          "windows");
  REQUIRE(overrides.has_value());
  CHECK(overrides->overrides.front().settings.options.at("Z") == "1");
}

TEST_CASE("manifest: what a dependency's system table may not hold") {
  CHECK(message(package + "[dependencies.a.windows]\nfind = [\"A\"]\n") ==
        "mud.toml:5: unknown key `dependencies.a.windows.find` in [dependencies.a.windows]");
  CHECK(parse_error(package + "[dependencies.a.windows]\nfind = [\"A\"]\n").help ==
        "`find` says what a CMake package name means, which is the same on every system");
  CHECK(message(package + "[dependencies.a.linux]\ngit = \"https://example.com/a\"\n") ==
        "mud.toml:5: unknown key `dependencies.a.linux.git` in [dependencies.a.linux]");
  // A folder is a source, the same on every system, as git and url are.
  CHECK(message(package + "[dependencies.a.windows]\npath = \"../a\"\n") ==
        "mud.toml:5: unknown key `dependencies.a.windows.path` in [dependencies.a.windows]");
  CHECK(parse_error(package + "[dependencies.a.windows]\npath = \"../a\"\n").help ==
        "the source and the version are the same on every system; a system table holds "
        "settings only");
  CHECK(message(package + "[dependencies.a.linux]\nversion = \"1\"\n") ==
        "mud.toml:5: unknown key `dependencies.a.linux.version` in [dependencies.a.linux]");
  CHECK(message(package + "[dependencies.a.linux.macos]\n") ==
        "mud.toml:4: unknown key `dependencies.a.linux.macos` in [dependencies.a.linux]");
  CHECK(message(package + "[dependencies.a.freebsd]\noptions = { A = 1 }\n") ==
        "mud.toml:4: unknown key `freebsd` in [dependencies.a]");
  CHECK(message(package + "[dependencies.a.windows]\nfeatures = [\"x\"]\n") ==
        "mud.toml:5: `dependencies.a.windows.features` is not supported yet");
  CHECK(message(package + "[dependencies.a.windows]\noptions = { CMAKE_BUILD_TYPE = \"x\" }\n")
            .find("`dependencies.a.windows.options.CMAKE_BUILD_TYPE` is reserved") !=
        std::string::npos);
  CHECK(message(package + "[dependencies.a.windows]\noptions = { A = { unset = false } }\n") ==
        "mud.toml:5: `dependencies.a.windows.options.A` must be a string, a boolean, an integer "
        "or `{ unset = true }`, found a table");
  CHECK(message(package + "[dependencies.a]\nurl = \"https://e.com/a.tgz\"\nsha256 = \"" +
                valid_sha + "\"\n[dependencies.a.linux]\nsubmodules = true\n") ==
        "mud.toml:7: `dependencies.a.linux.submodules` needs a `git` source");
  CHECK(message(package + "[dependencies.a.windows]\nbuild = \"sources\"\n") ==
        "mud.toml:4: `dependencies.a` on windows: `build = \"sources\"` needs a `sources` table");
  CHECK(message(package +
                "[dependencies.a.windows]\nbuild = \"sources\"\n"
                "sources = { include = [\".\"], windows = { links = [\"x\"] } }\n") ==
        "mud.toml:6: `dependencies.a`: unknown key `windows.sources.windows`");
}

TEST_CASE("manifest: a source with a user name or a password is refused") {
  const std::string sha = std::string(64, 'a');
  for (const std::string& source :
       {std::string("git = \"https://u:secret@e/x\""), std::string("git = \"https://secret@e/x\""),
        std::string("git = \"ssh://git:secret@e/x\""),
        "url = \"https://u:secret@e/x.tgz\", sha256 = \"" + sha + "\"",
        "version = \"1\", vendor = { v = { url = \"https://u:secret@e/v.tgz\", sha256 = \"" + sha +
            "\" } }"}) {
    CAPTURE(source);
    const mud::Error error = parse_error(with_dep("a = { " + source + " }"));
    CHECK(error.message.find("holds a user name or a password") != std::string::npos);
    CHECK(error.message.find("secret") == std::string::npos);
    CHECK_FALSE(error.help.empty());
  }
}

TEST_CASE("manifest: the profiles that have a dependency") {
  using Names = std::vector<std::string>;
  CHECK(dep(R"(fmt = "12")").only.profiles.empty());
  CHECK(dep(R"(fmt = { version = "12", profiles = ["dev"] })").only.profiles == Names{"dev"});
  CHECK(dep(R"(fmt = { profiles = ["release", "release"] })").only.profiles == Names{"release"});
  // All there are: what no `profiles` means.
  CHECK(dep(R"(fmt = { profiles = ["release", "dev"] })").only.profiles.empty());

  mud::Error error = parse_error(with_dep(R"(fmt = { profiles = ["dev", "debug"] })"));
  CHECK(has(error.message, "`dependencies.fmt.profiles` names a profile that does not exist: `debug`"));
  CHECK(error.help == "the profiles are: dev, release");
  error = parse_error(with_dep("fmt = { profiles = [] }"));
  CHECK(has(error.message, "`dependencies.fmt.profiles` is empty"));
  CHECK(has(error.help, "dev, release"));
  CHECK(has(message(with_dep(R"(fmt = { profiles = "dev" })")), "must be an array of strings"));

  error = parse_error(with_dep(R"(fmt = { windows = { profiles = ["dev"] } })"));
  CHECK(has(error.message, "unknown key `dependencies.fmt.windows.profiles`"));
  CHECK(has(error.help, "said once for all systems"));
  error = parse_error(package + "[overrides]\nfmt = { profiles = [\"dev\"] }\n");
  CHECK(has(error.message, "`overrides.fmt.profiles` has no meaning in [overrides]"));
}

TEST_CASE("manifest: a build of a profile leaves out what the others have") {
  const mud::Manifest all = parse_ok(package +
                                     "[dependencies]\nfmt = \"12\"\n"
                                     "tracy = { version = \"0.15\", profiles = [\"dev\"] }\n"
                                     "[dev-dependencies]\n"
                                     "catch2 = { version = \"3\", profiles = [\"release\"] }\n");
  CHECK_FALSE(all.by_profile);
  mud::Manifest release = all;
  mud::choose_build(release, "release");
  CHECK(release.by_profile);
  REQUIRE(release.dependencies.size() == 1);
  CHECK(release.dependencies[0].name == "fmt");
  CHECK(release.dev_dependencies.size() == 1);
  REQUIRE(release.left_out.size() == 1);
  CHECK(release.left_out[0].name == "tracy");
  mud::Manifest dev = all;
  mud::choose_build(dev, "dev");
  CHECK(dev.dependencies.size() == 2);
  CHECK(dev.dev_dependencies.empty());
  REQUIRE(dev.left_out.size() == 1);
  CHECK(dev.left_out[0].name == "catch2");
  mud::Manifest plain = parse_ok(with_dep("fmt = \"12\""));
  mud::choose_build(plain, "release");
  CHECK_FALSE(plain.by_profile);
}
