// The example manifests of docs/contracts/manifest.md, copied from it exactly.
#include "doctest/doctest.h"

#include <string>
#include <variant>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

using Strings = std::vector<std::string>;

// "Schema", up to the reserved `root` line.
const std::string schema = R"([package]                       # required
name = "game"                   # required. ^[a-z][a-z0-9_-]{0,63}$
version = "0.1.0"               # required. MAJOR.MINOR.PATCH, optional -prerelease
cpp = 23                        # optional. 11 | 14 | 17 | 20 | 23 | 26. Default 20
c = 17                          # optional. 99 | 11 | 17 | 23. Default: the compiler's default
description = "..."             # optional, not used by the build
license = "MIT"                 # optional, not used by the build
authors = ["..."]               # optional, not used by the build
repository = "https://..."      # optional, not used by the build

[build]                         # optional. Applies to every target of this package
defines = ["NAME", "NAME=VALUE"]  # private compile definitions
warnings = "default"            # "none" | "default" | "all". Default "default"
warnings-as-errors = false

[lib]                           # optional. Overrides the library conventions
type = "static"                 # "static" | "shared" | "header-only"
sources = ["src/**/*.cpp"]      # globs. Replaces the default source set
include = ["include"]           # public include directories. Replaces the default
defines = ["NAME=VALUE"]        # public definitions, seen by users of the library

[[bin]]                         # optional, repeatable
name = "tool"                   # required. Same pattern as package.name
main = "src/tool.cpp"           # required. The file that defines main()
sources = ["tools/*.cpp"]       # optional. Extra sources for this executable only

[[test]]                        # optional, repeatable. Same keys as [[bin]]
name = "parse"
main = "tests/parse.cpp"

[dependencies]                  # M1
[dev-dependencies]              # M1. Linked into tests only

[cmake]
options = { MYAPP_GPU = true }  # CMake cache variables for the project's own configure
script = "build.cmake"          # escape hatch. Default: "build.cmake" if that file exists
)";
const std::string schema_root_line =
    "root = \"CMakeLists.txt\"         # reserved (M2): wrapped mode\n";

// "Dependencies (M1)", up to the reserved registry line.
const std::string dependencies = R"([dependencies]
fmt    = { git = "https://github.com/fmtlib/fmt", tag = "11.2.0" }
mylib  = { git = "https://example.com/mylib.git", rev = "4f1c2ab..." }
other  = { git = "https://example.com/other.git", branch = "main" }
zlib   = { url = "https://zlib.net/zlib-1.3.1.tar.gz", sha256 = "..." }
local  = { path = "../local" }
)";
const std::string dependencies_registry_line =
    "sdl3   = \"3.2\"                  # reserved (M3): a registry dependency\n";

} // namespace

TEST_CASE("manifest: the schema example parses once its reserved key is left out") {
  const mud::Manifest m = parse_ok(schema);
  CHECK(m.name == "game");
  CHECK(m.version == "0.1.0");
  CHECK(m.cpp == 23);
  CHECK(m.c == 17);
  CHECK(m.defines == Strings{"NAME", "NAME=VALUE"});
  CHECK(m.warnings == mud::Warnings::standard);
  CHECK_FALSE(m.warnings_as_errors);

  REQUIRE(m.lib.has_value());
  CHECK(m.lib->type == mud::LibType::static_lib);
  CHECK(m.lib->sources == Strings{"src/**/*.cpp"});
  CHECK(m.lib->include == Strings{"include"});
  CHECK(m.lib->defines == Strings{"NAME=VALUE"});

  REQUIRE(m.bins.size() == 1);
  CHECK(m.bins[0].name == "tool");
  CHECK(m.bins[0].main == "src/tool.cpp");
  CHECK(m.bins[0].sources == Strings{"tools/*.cpp"});
  REQUIRE(m.tests.size() == 1);
  CHECK(m.tests[0].name == "parse");
  CHECK(m.tests[0].main == "tests/parse.cpp");
  CHECK(m.tests[0].sources.empty());

  CHECK(m.dependencies.empty());
  CHECK(m.dev_dependencies.empty());
  REQUIRE(m.cmake_options.size() == 1);
  CHECK(m.cmake_options.at("MYAPP_GPU") == mud::OptionValue(true));
  CHECK(m.script == "build.cmake");
}

TEST_CASE("manifest: the schema example as written is rejected for its reserved key") {
  CHECK(message(schema + schema_root_line) == "mud.toml:37: `cmake.root` is not supported yet");
}

TEST_CASE("manifest: the dependencies example parses once its reserved entry is left out") {
  const mud::Manifest m = parse_ok(package + dependencies);
  REQUIRE(m.dependencies.size() == 5);

  CHECK(m.dependencies[0].name == "fmt");
  CHECK(std::get<mud::GitSource>(m.dependencies[0].source).url == "https://github.com/fmtlib/fmt");
  CHECK(std::get<mud::GitSource>(m.dependencies[0].source).tag == "11.2.0");

  CHECK(m.dependencies[1].name == "local");
  CHECK(std::get<mud::PathSource>(m.dependencies[1].source).path == "../local");

  CHECK(m.dependencies[2].name == "mylib");
  CHECK(std::get<mud::GitSource>(m.dependencies[2].source).url == "https://example.com/mylib.git");
  CHECK(std::get<mud::GitSource>(m.dependencies[2].source).rev == "4f1c2ab...");

  CHECK(m.dependencies[3].name == "other");
  CHECK(std::get<mud::GitSource>(m.dependencies[3].source).branch == "main");

  CHECK(m.dependencies[4].name == "zlib");
  CHECK(std::get<mud::UrlSource>(m.dependencies[4].source).url ==
        "https://zlib.net/zlib-1.3.1.tar.gz");
  CHECK(std::get<mud::UrlSource>(m.dependencies[4].source).sha256 == "...");
}

TEST_CASE("manifest: the dependencies example as written is rejected for its registry entry") {
  CHECK(message(package + dependencies + dependencies_registry_line) ==
        "mud.toml:10: registry dependencies are not supported yet: `dependencies.sdl3`");
}

TEST_CASE("manifest: the keys of the dependency table in the contract") {
  const mud::Manifest m = parse_ok(package + R"([dependencies]
fmt = { git = "https://github.com/fmtlib/fmt", options = { KEY = "value" }, targets = ["fmt::fmt"], cpp = 17 }
)");
  REQUIRE(m.dependencies.size() == 1);
  CHECK(m.dependencies[0].options.at("KEY") == mud::OptionValue(std::string("value")));
  CHECK(m.dependencies[0].targets == Strings{"fmt::fmt"});
  CHECK(m.dependencies[0].cpp == 17);
}
