// [overrides]: entries of the [dependencies] form that settle a package of the graph.
#include "doctest/doctest.h"

#include <map>
#include <string>
#include <variant>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

const std::string valid_rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
const std::string valid_sha =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

// `text` with every mention of the [dependencies] table changed to [overrides].
std::string as_override(std::string text) {
  for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
           {"`dependencies.", "`overrides."}, {"[dependencies", "[overrides"}}) {
    for (std::size_t at = text.find(from); at != std::string::npos;
         at = text.find(from, at + to.size())) {
      text.replace(at, from.size(), to);
    }
  }
  return text;
}

} // namespace

TEST_CASE("manifest: [overrides] reads every form a dependency entry has") {
  const mud::Manifest m = parse_ok(package + R"(
[dependencies]
curl = "8"

[overrides]
openssl = "3.5.4"
zlib    = { git = "https://github.com/me/zlib", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }
nghttp2 = { options = { ENABLE_LIB_ONLY = false } }
)");
  REQUIRE(m.dependencies.size() == 1);
  CHECK(m.dev_dependencies.empty());
  REQUIRE(m.overrides.size() == 3);
  CHECK(m.overrides[0].name == "nghttp2");
  CHECK_FALSE(m.overrides[0].source.has_value());
  CHECK(m.overrides[0].version.empty());
  CHECK(m.overrides[0].settings.options ==
        std::map<std::string, std::string>{{"ENABLE_LIB_ONLY", "OFF"}});
  CHECK(m.overrides[1].name == "openssl");
  CHECK(m.overrides[1].version == "3.5.4");
  CHECK(m.overrides[2].name == "zlib");
  REQUIRE(m.overrides[2].source.has_value());
  const auto& git = std::get<mud::GitSource>(*m.overrides[2].source);
  CHECK(git.url == "https://github.com/me/zlib");
  CHECK(git.rev == valid_rev);

  // The same entry gives the same Dependency in either table.
  const std::string entry = "fmt = { git = \"u\", branch = \"dev\", options = { A = 1 }, "
                            "targets = [\"fmt::fmt\"], cpp = 17, subdir = \"x\", "
                            "find = [\"FMT\"], submodules = [\"ext/a\"] }\n";
  const mud::Manifest as_dep = parse_ok(package + "[dependencies]\n" + entry);
  const mud::Manifest as_ovr = parse_ok(package + "[overrides]\n" + entry);
  REQUIRE(as_ovr.overrides.size() == 1);
  CHECK(as_ovr.dependencies.empty());
  CHECK(as_ovr.overrides[0].name == as_dep.dependencies[0].name);
  CHECK(as_ovr.overrides[0].version == as_dep.dependencies[0].version);
  CHECK(as_ovr.overrides[0].settings == as_dep.dependencies[0].settings);
  CHECK(std::get<mud::GitSource>(*as_ovr.overrides[0].source).branch == "dev");

  CHECK(parse_ok(package + "[overrides]\n").overrides.empty());
}

TEST_CASE("manifest: an [overrides] entry fails exactly as a [dependencies] entry does") {
  const std::vector<std::string> entries = {
      "fmt = 11",
      "fmt = \"12.x\"",
      "Fmt = \"1\"",
      "fmt = { git = \"u\", url = \"v\", sha256 = \"" + valid_sha + "\" }",
      "fmt = { git = \"u\", version = \"12\" }",
      "a = { tag = \"1\" }",
      "a = { git = \"u\", tag = \"1\", branch = \"main\" }",
      "a = { git = \"u\", rev = \"abc\" }",
      "a = { url = \"u\" }",
      "a = { git = \"\" }",
      "a = { options = { RATIO = 0.5 } }",
      "a = { options = { CMAKE_INSTALL_PREFIX = \"/x\" } }",
      "a = { targets = [\"a b\"] }",
      "a = { cpp = 18 }",
      "a = { subdir = \"../x\" }",
      "a = { find = [\"\"] }",
      "a = { module-only = [\"Other\"], find = [\"A\"] }",
      "a = { url = \"u\", sha256 = \"" + valid_sha + "\", submodules = true }",
      "a = { build = \"sources\" }",
      "a = { path = \"..\\\\a\" }",
      "a = { path = \"../a\", git = \"u\" }",
      "a = { path = \"../a\", version = \"1\" }",
      "a = { features = [\"x\"] }",
      "fmt = { git = \"u\", tga = \"11\" }",
      "fmt = { git = \"u\", extra = \"11\" }",
  };
  for (const std::string& entry : entries) {
    CAPTURE(entry);
    const mud::Error as_dep = parse_error(package + "[dependencies]\n" + entry + "\n");
    const mud::Error as_ovr = parse_error(package + "[overrides]\n" + entry + "\n");
    CHECK(as_ovr.message == as_override(as_dep.message));
    CHECK(as_ovr.help == as_dep.help);
  }
}

TEST_CASE("manifest: the [overrides] table itself") {
  CHECK(message("overrides = \"fmt\"\n" + package) ==
        "mud.toml:1: `overrides` must be a table, found a string");
  CHECK(message(package + "[[overrides]]\n") ==
        "mud.toml:4: `overrides` must be a table, found an array");
  // A misspelt table name is an unknown table, with the suggestion.
  const mud::Error error = parse_error(package + "[override]\nfmt = \"12\"\n");
  CHECK(error.message == "mud.toml:4: unknown table [override]");
  CHECK(error.help == "did you mean `overrides`?");
}

TEST_CASE("manifest: a name cannot be both overridden and a dependency") {
  mud::Error error = parse_error(package + R"(
[dependencies]
fmt = "12"
[overrides]
fmt = { git = "https://example.com/fmt" }
)");
  CHECK(error.message == "mud.toml:8: `fmt` is in both [overrides] and [dependencies]");
  CHECK(error.help == "put its settings on the dependency itself and remove it from [overrides]");

  error = parse_error(package + R"(
[overrides]
doctest = { options = { DOCTEST_NO_INSTALL = false } }
[dev-dependencies]
doctest = "2"
)");
  CHECK(error.message == "mud.toml:6: `doctest` is in both [overrides] and [dev-dependencies]");
  CHECK(has(error.help, "dependency itself"));
}

TEST_CASE("manifest: an override claims its CMake package names like a dependency") {
  CHECK(message(package + "[dependencies]\na = { find = [\"Foo\"] }\n[overrides]\n"
                          "b = { find = [\"FOO\"] }\n") ==
        "mud.toml:7: dependencies `a` and `b` both claim CMake package name `FOO`");
  CHECK(message(package + "[overrides]\nzlib = \"1\"\nother = { find = [\"ZLIB\"] }\n") ==
        "mud.toml:5: dependencies `other` and `zlib` both claim CMake package name `zlib`");
}
