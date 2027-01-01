// Byte-preserving manifest text edits: with_dependency and without_dependency.
#include "doctest/doctest.h"

#include <string>
#include <utility>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

const std::string valid_rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
const std::string valid_sha =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";

mud::Dependency index_dep(std::string name, std::string version = "") {
  mud::Dependency d;
  d.name = std::move(name);
  d.version = std::move(version);
  return d;
}

mud::Dependency git_dep(std::string name, std::string url, std::string tag = "",
                        std::string rev = "", std::string branch = "") {
  mud::Dependency d;
  d.name = std::move(name);
  d.source = mud::GitSource{std::move(url), std::move(tag), std::move(rev), std::move(branch)};
  return d;
}

mud::Dependency url_dep(std::string name, std::string url, std::string sha256) {
  mud::Dependency d;
  d.name = std::move(name);
  d.source = mud::UrlSource{std::move(url), std::move(sha256)};
  return d;
}

std::string edit_ok(const mud::Result<std::string>& result) {
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  return *result;
}

mud::Error edit_error(const mud::Result<std::string>& result) {
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().exit_code == mud::exit_usage);
  return result.error();
}

} // namespace

TEST_CASE("manifest edit: with_dependency preserves comments, spacing and key order") {
  const std::string before = R"(# top comment
[package]
version = "0.1.0"
name    = "game"

[dependencies] # runtime deps
# formatting
fmt    = "12" # pinned

# build settings
[build]
warnings = "all"
)";
  const std::string expected = R"(# top comment
[package]
version = "0.1.0"
name    = "game"

[dependencies] # runtime deps
# formatting
fmt    = "12" # pinned
zlib = "1.3.2"

# build settings
[build]
warnings = "all"
)";
  const std::string after = edit_ok(mud::with_dependency(before, false, index_dep("zlib", "1.3.2")));
  CHECK(after == expected);
  const mud::Manifest parsed = parse_ok(after);
  REQUIRE(parsed.dependencies.size() == 2);
  CHECK(parsed.dependencies[1].name == "zlib");
  CHECK(parsed.dependencies[1].version == "1.3.2");
}

TEST_CASE("manifest edit: with_dependency formats index, git, url and quoted names") {
  const std::string base = package + "\n[dependencies]\n";

  CHECK(edit_ok(mud::with_dependency(base, false, index_dep("zlib"))) ==
        base + "zlib = \"*\"\n");
  CHECK(edit_ok(mud::with_dependency(base, false, git_dep("plain", "https://example.com/p.git"))) ==
        base + "plain = { git = \"https://example.com/p.git\" }\n");
  CHECK(edit_ok(mud::with_dependency(base, false,
                                     git_dep("mylib", "https://example.com/m.git", "v1.2"))) ==
        base + "mylib = { git = \"https://example.com/m.git\", tag = \"v1.2\" }\n");
  CHECK(edit_ok(mud::with_dependency(
            base, false, git_dep("other", "https://example.com/o.git", "", "", "main"))) ==
        base + "other = { git = \"https://example.com/o.git\", branch = \"main\" }\n");
  CHECK(edit_ok(mud::with_dependency(
            base, false, git_dep("exact", "https://example.com/e.git", "", valid_rev))) ==
        base + "exact = { git = \"https://example.com/e.git\", rev = \"" + valid_rev + "\" }\n");
  CHECK(edit_ok(mud::with_dependency(
            base, false, url_dep("arch", "https://example.com/a.tar.gz", valid_sha))) ==
        base + "arch = { url = \"https://example.com/a.tar.gz\", sha256 = \"" + valid_sha +
            "\" }\n");

  mud::Dependency local;
  local.name = "local";
  local.source = mud::PathSource{"../local lib"};
  CHECK(edit_ok(mud::with_dependency(base, false, local)) ==
        base + "local = { path = \"../local lib\" }\n");

  // Names with '+' or '.' must be quoted to stay valid TOML keys.
  const std::string quoted = edit_ok(mud::with_dependency(base, false, index_dep("lib++", "1.0")));
  CHECK(quoted == base + "\"lib++\" = \"1.0\"\n");
  CHECK(parse_ok(quoted).dependencies[0].name == "lib++");
}

TEST_CASE("manifest edit: with_dependency creates a missing table at the end") {
  const std::string after = edit_ok(mud::with_dependency(package, false, index_dep("fmt", "12")));
  CHECK(after == package + "\n[dependencies]\nfmt = \"12\"\n");
  CHECK(parse_ok(after).dependencies.size() == 1);

  const std::string dev_after =
      edit_ok(mud::with_dependency(after, true, index_dep("catch2", "3.7")));
  CHECK(dev_after == after + "\n[dev-dependencies]\ncatch2 = \"3.7\"\n");
  CHECK(parse_ok(dev_after).dev_dependencies.size() == 1);

  // A fake `[dependencies]` inside a multiline string is not mistaken for a table header.
  const std::string with_multiline =
      package + "description = \"\"\"\n[dependencies]\nfake = \"1\"\n\"\"\"\n";
  const std::string edited =
      edit_ok(mud::with_dependency(with_multiline, false, index_dep("fmt", "12")));
  CHECK(edited == with_multiline + "\n[dependencies]\nfmt = \"12\"\n");
  CHECK(parse_ok(edited).dependencies.size() == 1);

  // Only a sub-table [dependencies.fmt] exists: adding [dependencies] at EOF is valid TOML.
  const std::string subtable = package + "\n[dependencies.fmt]\ngit = \"https://example.com/f\"\n";
  const std::string with_second =
      edit_ok(mud::with_dependency(subtable, false, index_dep("zlib", "1.3")));
  CHECK(with_second == subtable + "\n[dependencies]\nzlib = \"1.3\"\n");
  CHECK(parse_ok(with_second).dependencies.size() == 2);
}

TEST_CASE("manifest edit: with_dependency rejects inline tables, dotted keys and duplicates") {
  const std::string inline_toml = "dependencies = { fmt = \"12\" }\n" + package;
  mud::Error err = edit_error(mud::with_dependency(inline_toml, false, index_dep("zlib", "1.3")));
  CHECK(has(err.help, "zlib = \"1.3\""));

  const std::string dotted_toml = "dependencies.fmt = \"12\"\n" + package;
  err = edit_error(mud::with_dependency(dotted_toml, false, index_dep("zlib", "1.3")));
  CHECK(has(err.help, "zlib = \"1.3\""));

  // Duplicate in the same table or in the other table.
  const std::string with_fmt = package + "\n[dependencies]\nfmt = \"12\"\n";
  err = edit_error(mud::with_dependency(with_fmt, false, index_dep("fmt", "12")));
  CHECK(has(err.message, "`fmt`"));
  CHECK(has(err.message, "[dependencies]"));
  CHECK(has(err.help, "mud.toml"));

  err = edit_error(mud::with_dependency(with_fmt, true, index_dep("fmt", "12")));
  CHECK(has(err.message, "`fmt`"));
  CHECK(has(err.message, "[dependencies]"));
  CHECK(has(err.help, "mud.toml"));

  const std::string with_dev = package + "\n[dev-dependencies]\ncatch2 = \"3\"\n";
  err = edit_error(mud::with_dependency(with_dev, false, index_dep("catch2", "3")));
  CHECK(has(err.message, "[dev-dependencies]"));
  CHECK(has(err.help, "mud.toml"));
}

TEST_CASE("manifest edit: without_dependency removes a line and preserves every other byte") {
  const std::string before = R"(# header
[package]
name = "game"
version = "0.1.0"

[dependencies]
# keep this comment
fmt = "12" # trailing
zlib = { git = "https://example.com/zlib.git", targets = [
  "ZLIB::ZLIB", # comment with ]
] }
"lib++" = "1.0"

[dev-dependencies]
catch2 = "3"
)";
  const std::string without_zlib = edit_ok(mud::without_dependency(before, "zlib"));
  const std::string expected_without_zlib = R"(# header
[package]
name = "game"
version = "0.1.0"

[dependencies]
# keep this comment
fmt = "12" # trailing
"lib++" = "1.0"

[dev-dependencies]
catch2 = "3"
)";
  CHECK(without_zlib == expected_without_zlib);
  CHECK(parse_ok(without_zlib).dependencies.size() == 2);

  // Removing from [dev-dependencies] leaves [dependencies] untouched.
  const std::string without_catch = edit_ok(mud::without_dependency(without_zlib, "catch2"));
  CHECK(without_catch == R"(# header
[package]
name = "game"
version = "0.1.0"

[dependencies]
# keep this comment
fmt = "12" # trailing
"lib++" = "1.0"

[dev-dependencies]
)");
  CHECK(parse_ok(without_catch).dev_dependencies.empty());

  // Removing a quoted key.
  const std::string without_libpp = edit_ok(mud::without_dependency(without_catch, "lib++"));
  CHECK(parse_ok(without_libpp).dependencies.size() == 1);
  CHECK(parse_ok(without_libpp).dependencies[0].name == "fmt");
}

TEST_CASE("manifest edit: without_dependency removes a dependency table with those below it") {
  const std::string before = R"([package]
name = "game"
version = "0.1.0"

[dependencies.fmt]
git = "https://github.com/fmtlib/fmt"
tag = "12.0.0"

[dependencies.fmt.options]
FMT_INSTALL = true

[build]
warnings = "all"
)";
  const std::string after = edit_ok(mud::without_dependency(before, "fmt"));
  CHECK(after == R"([package]
name = "game"
version = "0.1.0"

[build]
warnings = "all"
)");
  CHECK(parse_ok(after).dependencies.empty());
}

TEST_CASE("manifest edit: without_dependency keeps the comments after a dependency table") {
  const std::string before = R"([package]
name = "game"
version = "0.1.0"

[dependencies.fmt]
version = "12" # the newest
# which goes with the entry
[dependencies.fmt.options]
FMT_INSTALL = true

# Warnings are errors in CI: do not remove
[build]
warnings-as-errors = true

[dependencies.zlib]
version = "1.3"
# the last line
)";
  const std::string without_fmt = edit_ok(mud::without_dependency(before, "fmt"));
  CHECK(without_fmt == R"([package]
name = "game"
version = "0.1.0"

# Warnings are errors in CI: do not remove
[build]
warnings-as-errors = true

[dependencies.zlib]
version = "1.3"
# the last line
)");
  CHECK(edit_ok(mud::without_dependency(without_fmt, "zlib")) == R"([package]
name = "game"
version = "0.1.0"

# Warnings are errors in CI: do not remove
[build]
warnings-as-errors = true

# the last line
)");
}

TEST_CASE("manifest edit: without_dependency errors on missing entry and unsupported forms") {
  mud::Error err = edit_error(mud::without_dependency(package, "fmt"));
  CHECK(has(err.message, "`fmt`"));

  const std::string inline_toml = "dependencies = { fmt = \"12\", zlib = \"1.3\" }\n" + package;
  err = edit_error(mud::without_dependency(inline_toml, "fmt"));
  CHECK(has(err.help, "mud.toml"));

  const std::string dotted_top = "dependencies.fmt = \"12\"\n" + package;
  err = edit_error(mud::without_dependency(dotted_top, "fmt"));
  CHECK(has(err.help, "mud.toml"));

  const std::string dotted_inner = package + "[dependencies]\nfmt.git = \"https://example.com/f\"\n";
  err = edit_error(mud::without_dependency(dotted_inner, "fmt"));
  CHECK(has(err.help, "mud.toml"));
}

TEST_CASE("manifest edit: with_dependency writes the profiles of each form") {
  const std::string base = "[dependencies]\n";
  mud::Dependency index = index_dep("tracy", "0.15.1");
  index.only.profiles = {"dev"};
  CHECK(edit_ok(mud::with_dependency(base, false, index)) ==
        base + "tracy = { version = \"0.15.1\", profiles = [\"dev\"] }\n");
  mud::Dependency git = git_dep("plain", "https://example.com/p.git");
  git.only.profiles = {"release"};
  CHECK(edit_ok(mud::with_dependency(base, false, git)) ==
        base + "plain = { git = \"https://example.com/p.git\", profiles = [\"release\"] }\n");
}
