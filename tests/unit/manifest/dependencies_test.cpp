// [dependencies] and [dev-dependencies].
#include "doctest/doctest.h"

#include <string>
#include <variant>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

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

TEST_CASE("manifest: a git dependency with a tag, a rev, a branch or none") {
  mud::Dependency d = dep(R"(fmt = { git = "https://github.com/fmtlib/fmt", tag = "11.2.0" })");
  CHECK(d.name == "fmt");
  REQUIRE(std::holds_alternative<mud::GitSource>(d.source));
  CHECK(std::get<mud::GitSource>(d.source).url == "https://github.com/fmtlib/fmt");
  CHECK(std::get<mud::GitSource>(d.source).tag == "11.2.0");
  CHECK(std::get<mud::GitSource>(d.source).rev.empty());
  CHECK(std::get<mud::GitSource>(d.source).branch.empty());
  CHECK(d.options.empty());
  CHECK(d.targets.empty());
  CHECK_FALSE(d.cpp.has_value());

  d = dep(R"(mylib = { git = "https://example.com/mylib.git", rev = "4f1c2ab" })");
  CHECK(std::get<mud::GitSource>(d.source).tag.empty());
  CHECK(std::get<mud::GitSource>(d.source).rev == "4f1c2ab");
  CHECK(std::get<mud::GitSource>(d.source).branch.empty());

  d = dep(R"(other = { git = "git@example.com:team/other.git", branch = "main" })");
  CHECK(std::get<mud::GitSource>(d.source).url == "git@example.com:team/other.git");
  CHECK(std::get<mud::GitSource>(d.source).branch == "main");

  // No tag, rev or branch means the default branch.
  d = dep(R"(plain = { git = "https://example.com/plain.git" })");
  CHECK(std::get<mud::GitSource>(d.source).tag.empty());
  CHECK(std::get<mud::GitSource>(d.source).rev.empty());
  CHECK(std::get<mud::GitSource>(d.source).branch.empty());
}

TEST_CASE("manifest: a git dependency takes at most one of tag, rev, branch") {
  const std::string expected =
      "mud.toml:5: `dependencies.fmt` takes at most one of `tag`, `rev` or `branch`";
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = "1", rev = "abc" })")) == expected);
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = "1", branch = "main" })")) == expected);
  CHECK(message(with_dep(R"(fmt = { git = "u", rev = "abc", branch = "main" })")) == expected);
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = "1", rev = "abc", branch = "main" })")) ==
        expected);
}

TEST_CASE("manifest: a url dependency requires sha256") {
  const mud::Dependency d =
      dep(R"(zlib = { url = "https://zlib.net/zlib-1.3.1.tar.gz", sha256 = "9a93b2b7" })");
  REQUIRE(std::holds_alternative<mud::UrlSource>(d.source));
  CHECK(std::get<mud::UrlSource>(d.source).url == "https://zlib.net/zlib-1.3.1.tar.gz");
  CHECK(std::get<mud::UrlSource>(d.source).sha256 == "9a93b2b7");

  CHECK(message(with_dep(R"(zlib = { url = "https://zlib.net/zlib-1.3.1.tar.gz" })")) ==
        "mud.toml:5: `dependencies.zlib` has a `url` source, which requires `sha256`");
}

TEST_CASE("manifest: a path dependency may leave the project") {
  mud::Dependency d = dep(R"(local = { path = "../local" })");
  REQUIRE(std::holds_alternative<mud::PathSource>(d.source));
  CHECK(std::get<mud::PathSource>(d.source).path == "../local");

  CHECK(std::get<mud::PathSource>(dep(R"(a = { path = "/opt/libs/a" })").source).path ==
        "/opt/libs/a");
  CHECK(std::get<mud::PathSource>(dep(R"(a = { path = "C:/libs/a" })").source).path == "C:/libs/a");
  CHECK(std::get<mud::PathSource>(dep(R"(a = { path = "vendor/a" })").source).path == "vendor/a");
  // Stored as written.
  CHECK(std::get<mud::PathSource>(dep(R"(a = { path = "./x/../a/" })").source).path == "./x/../a/");

  CHECK(message(with_dep(R"(a = { path = '..\a' })")) ==
        "mud.toml:5: `dependencies.a.path` must use `/` as the separator: `..\\a`");
}

TEST_CASE("manifest: a dependency needs exactly one source") {
  CHECK(message(with_dep("fmt = {}")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
  CHECK(message(with_dep(R"(fmt = { cpp = 17 })")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
  CHECK(message(with_dep(R"(fmt = { tag = "11.2.0" })")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
  CHECK(message(with_dep(R"(fmt = { git = "u", path = "../fmt" })")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
  CHECK(message(with_dep(R"(fmt = { git = "u", url = "v", sha256 = "s" })")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
  CHECK(message(with_dep(R"(fmt = { url = "v", sha256 = "s", path = "p" })")) ==
        "mud.toml:5: `dependencies.fmt` needs exactly one of `git`, `url` or `path`");
}

TEST_CASE("manifest: tag, rev, branch and sha256 need the matching source") {
  CHECK(message(with_dep(R"(a = { path = "../a", tag = "1" })")) ==
        "mud.toml:5: `dependencies.a.tag` needs a `git` source");
  CHECK(message(with_dep(R"(a = { path = "../a", rev = "abc" })")) ==
        "mud.toml:5: `dependencies.a.rev` needs a `git` source");
  CHECK(message(with_dep(R"(a = { url = "u", sha256 = "s", branch = "main" })")) ==
        "mud.toml:5: `dependencies.a.branch` needs a `git` source");
  CHECK(message(with_dep(R"(a = { git = "u", sha256 = "s" })")) ==
        "mud.toml:5: `dependencies.a.sha256` needs a `url` source");
  CHECK(message(with_dep(R"(a = { path = "p", sha256 = "s" })")) ==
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
  CHECK(message(with_dep(R"(a = { url = "" , sha256 = "s" })")) ==
        "mud.toml:5: `dependencies.a.url` must not be empty");
  CHECK(message(with_dep(R"(a = { url = "u", sha256 = "" })")) ==
        "mud.toml:5: `dependencies.a.sha256` must not be empty");
  CHECK(message(with_dep(R"(a = { path = "" })")) ==
        "mud.toml:5: `dependencies.a.path` must not be empty");
}

TEST_CASE("manifest: options, targets and cpp are valid with any source") {
  for (const char* source :
       {R"(git = "u", tag = "1")", R"(url = "u", sha256 = "s")", R"(path = "../p")"}) {
    CAPTURE(source);
    const mud::Dependency d =
        dep(std::string("fmt = { ") + source +
            R"(, options = { FMT_DOC = false, FMT_MODE = "fast", FMT_LEVEL = 3 })"
            R"(, targets = ["fmt::fmt", "fmt::fmt-header-only"], cpp = 17 })");
    REQUIRE(d.options.size() == 3);
    CHECK(d.options.at("FMT_DOC") == mud::OptionValue(false));
    CHECK(d.options.at("FMT_MODE") == mud::OptionValue(std::string("fast")));
    CHECK(d.options.at("FMT_LEVEL") == mud::OptionValue(std::int64_t{3}));
    CHECK(d.targets == std::vector<std::string>{"fmt::fmt", "fmt::fmt-header-only"});
    CHECK(d.cpp == 17);
  }
}

TEST_CASE("manifest: options, targets and cpp errors") {
  CHECK(
      message(with_dep(R"(a = { path = "p", options = { RATIO = 0.5 } })")) ==
      "mud.toml:5: `dependencies.a.options.RATIO` must be a string, a boolean or an integer, found "
      "a float");
  CHECK(message(with_dep(R"(a = { path = "p", options = ["X=1"] })")) ==
        "mud.toml:5: `dependencies.a.options` must be a table, found an array");
  CHECK(message(with_dep(R"(a = { path = "p", targets = "a::a" })")) ==
        "mud.toml:5: `dependencies.a.targets` must be an array of strings, found a string");
  CHECK(message(with_dep(R"(a = { path = "p", targets = [1] })")) ==
        "mud.toml:5: `dependencies.a.targets` must be an array of strings, found an integer");
  CHECK(message(with_dep(R"(a = { path = "p", targets = [""] })")) ==
        "mud.toml:5: `dependencies.a.targets` must not contain an empty name");
  CHECK(message(with_dep(R"(a = { path = "p", cpp = 18 })")) ==
        "mud.toml:5: `dependencies.a.cpp` must be one of 11, 14, 17, 20, 23, 26, found 18");
  CHECK(message(with_dep(R"(a = { path = "p", cpp = "17" })")) ==
        "mud.toml:5: `dependencies.a.cpp` must be an integer, found a string");
}

TEST_CASE("manifest: dependency option name pattern") {
  for (const char* name : {"A", "_", "FMT_DOC", "fmt-opt", "fmt.opt", "A1_b.c-2"}) {
    CAPTURE(name);
    const mud::Dependency d =
        dep(std::string("a = { path = \"p\", options = { \"") + name + "\" = true } }");
    CHECK(d.options.at(name) == mud::OptionValue(true));
  }
  for (const char* name : {"", "1A", ".A", "-A", "A=B", "A B", "A:B", "A*B"}) {
    CAPTURE(name);
    const mud::Error error = parse_error(
        with_dep(std::string("a = { path = \"p\", options = { \"") + name + "\" = 1 } }"));
    CHECK(error.message == std::string("mud.toml:5: invalid option name `") + name +
                               "` in [dependencies.a.options]");
    CHECK(has(error.help, "letter or `_`"));
  }
  CHECK(message(package + "[dev-dependencies.doctest]\npath = \"p\"\n\n"
                          "[dev-dependencies.doctest.options]\n\"BAD KEY\" = true\n") ==
        "mud.toml:8: invalid option name `BAD KEY` in [dev-dependencies.doctest.options]");
}

TEST_CASE("manifest: dependency type errors") {
  CHECK(message(with_dep("fmt = 11")) ==
        "mud.toml:5: `dependencies.fmt` must be a table, found an integer");
  CHECK(message(with_dep("fmt = true")) ==
        "mud.toml:5: `dependencies.fmt` must be a table, found a boolean");
  CHECK(message(with_dep(R"(fmt = ["https://example.com/fmt"])")) ==
        "mud.toml:5: `dependencies.fmt` must be a table, found an array");
  CHECK(message(with_dep("fmt = { git = 1 }")) ==
        "mud.toml:5: `dependencies.fmt.git` must be a string, found an integer");
  CHECK(message(with_dep(R"(fmt = { git = "u", tag = 11 })")) ==
        "mud.toml:5: `dependencies.fmt.tag` must be a string, found an integer");
  CHECK(message(with_dep(R"(fmt = { url = "u", sha256 = 0 })")) ==
        "mud.toml:5: `dependencies.fmt.sha256` must be a string, found an integer");
  CHECK(message(with_dep("fmt = { path = false }")) ==
        "mud.toml:5: `dependencies.fmt.path` must be a string, found a boolean");
  CHECK(message("dependencies = \"fmt\"\n" + package) ==
        "mud.toml:1: `dependencies` must be a table, found a string");
  CHECK(message(package + "[[dev-dependencies]]\n") ==
        "mud.toml:4: `dev-dependencies` must be a table, found an array");
}

TEST_CASE("manifest: dependency name pattern") {
  for (const char* name : {"fmt", "7zip", "a", "0", "a.b+c-d_e", "lib++", "nlohmann_json"}) {
    CAPTURE(name);
    CHECK(dep(std::string("\"") + name + "\" = { path = \"p\" }").name == name);
  }
  for (const char* name : {"", "Fmt", "fMT", "_x", ".x", "-x", "+x", "a b", "a/b", "a:b"}) {
    CAPTURE(name);
    const mud::Error error =
        parse_error(with_dep(std::string("\"") + name + "\" = { path = \"p\" }"));
    CHECK(error.message ==
          std::string("mud.toml:5: invalid dependency name `") + name + "` in [dependencies]");
    CHECK(has(error.help, "lower-case letter or a digit"));
  }
  CHECK(message(package + "[dev-dependencies]\nCatch2 = { path = \"p\" }\n") ==
        "mud.toml:5: invalid dependency name `Catch2` in [dev-dependencies]");
}

TEST_CASE("manifest: unknown dependency keys are errors, with a suggestion when one is close") {
  mud::Error error = parse_error(with_dep(R"(fmt = { git = "u", tga = "11.2.0" })"));
  CHECK(error.message == "mud.toml:5: unknown key `tga` in [dependencies.fmt]");
  CHECK(error.help == "did you mean `tag`?");

  error = parse_error(with_dep(R"(fmt = { git = "u", version = "11" })"));
  CHECK(error.message == "mud.toml:5: unknown key `version` in [dependencies.fmt]");
  CHECK(error.help.empty());

  error = parse_error(with_dep(R"(zlib = { url = "u", sha265 = "s" })"));
  CHECK(error.message == "mud.toml:5: unknown key `sha265` in [dependencies.zlib]");
  CHECK(error.help == "did you mean `sha256`?");
}

TEST_CASE("manifest: reserved dependency forms are rejected as not supported yet") {
  mud::Error error = parse_error(with_dep(R"(sdl3 = "3.2")"));
  CHECK(error.message ==
        "mud.toml:5: registry dependencies are not supported yet: `dependencies.sdl3`");
  CHECK(has(error.help, "git"));

  CHECK(message(package + "[dev-dependencies]\ncatch2 = \"3\"\n") ==
        "mud.toml:5: registry dependencies are not supported yet: `dev-dependencies.catch2`");
  CHECK(message(with_dep(R"(fmt = { git = "u", features = ["std"] })")) ==
        "mud.toml:5: `dependencies.fmt.features` is not supported yet");
  CHECK(message(with_dep(R"(fmt = { git = "u", default-features = false })")) ==
        "mud.toml:5: `dependencies.fmt.default-features` is not supported yet");
}

TEST_CASE("manifest: dependencies are sorted by name") {
  const mud::Manifest m = parse_ok(package + R"(
[dependencies]
zlib = { path = "../zlib" }
fmt = { path = "../fmt" }
"7zip" = { path = "../7zip" }
mylib = { path = "../mylib" }

[dev-dependencies]
doctest = { path = "../doctest" }
catch2 = { path = "../catch2" }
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
sha256 = "abc123"
)");
  REQUIRE(m.dependencies.size() == 1);
  CHECK(std::get<mud::GitSource>(m.dependencies[0].source).tag == "11.2.0");
  CHECK(m.dependencies[0].options.at("FMT_INSTALL") == mud::OptionValue(true));
  REQUIRE(m.dev_dependencies.size() == 1);
  CHECK(std::get<mud::UrlSource>(m.dev_dependencies[0].source).sha256 == "abc123");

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
fmt = { path = "../fmt" }
[dev-dependencies]
doctest = { path = "../doctest" }
fmt = { path = "../fmt" }
)");
  CHECK(error.message ==
        "mud.toml:9: dependency `fmt` is in both [dependencies] and [dev-dependencies]");
  CHECK(has(error.help, "[dependencies]"));
}
