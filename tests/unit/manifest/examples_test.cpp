// The example manifests of docs/contracts/manifest.md, copied from it exactly.
#include "doctest/doctest.h"

#include <string>
#include <variant>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

using Strings = std::vector<std::string>;

// "Schema", up to the wrapped-mode lines.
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

[dependencies]                  # optional. See "Dependencies"
[dev-dependencies]              # optional. The same form. Linked into tests only

[cmake]
options = { MYAPP_GPU = true }  # CMake cache variables for the project's own configure
script = "build.cmake"          # escape hatch. Default: "build.cmake" if that file exists
)";
const std::string schema_root_lines =
    "root = \"CMakeLists.txt\"         # wrapped mode: the project's own top-level CMakeLists.txt\n"
    "conventions = false             # wrapped mode only: apply the layout conventions\n";

// "Dependencies" example from manifest.md (with a 64-hex sha256).
const std::string dependencies = R"([dependencies]
fmt    = "12"                                                  # from the index, version 12 or higher
zlib   = "*"                                                   # from the index, any version
curl   = { version = "8.20", options = { CURL_ENABLE_SSL = true } }   # from the index, with settings
mylib  = { git = "https://example.com/mylib.git", tag = "v1.2" }
other  = { git = "https://example.com/other.git", branch = "main" }
exact  = { git = "https://example.com/exact.git", rev = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90" }
arch   = { url = "https://example.com/arch-1.0.tar.gz", sha256 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef" }
)";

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

TEST_CASE("manifest: the schema example as written parses, wrapped-mode lines included") {
  const mud::Manifest m = parse_ok(schema + schema_root_lines);
  CHECK(m.root == "CMakeLists.txt");
  CHECK_FALSE(m.conventions);
  CHECK_FALSE(parse_ok(schema).root);
}

TEST_CASE("manifest: the dependencies example parses") {
  const mud::Manifest m = parse_ok(package + dependencies);
  REQUIRE(m.dependencies.size() == 7);

  CHECK(m.dependencies[0].name == "arch");
  REQUIRE(m.dependencies[0].source.has_value());
  CHECK(std::get<mud::UrlSource>(*m.dependencies[0].source).url ==
        "https://example.com/arch-1.0.tar.gz");
  CHECK(std::get<mud::UrlSource>(*m.dependencies[0].source).sha256 ==
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

  CHECK(m.dependencies[1].name == "curl");
  CHECK_FALSE(m.dependencies[1].source.has_value());
  CHECK(m.dependencies[1].version == "8.20");
  CHECK(m.dependencies[1].settings.options.at("CURL_ENABLE_SSL") == "ON");

  CHECK(m.dependencies[2].name == "exact");
  REQUIRE(m.dependencies[2].source.has_value());
  CHECK(std::get<mud::GitSource>(*m.dependencies[2].source).rev ==
        "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90");

  CHECK(m.dependencies[3].name == "fmt");
  CHECK_FALSE(m.dependencies[3].source.has_value());
  CHECK(m.dependencies[3].version == "12");

  CHECK(m.dependencies[4].name == "mylib");
  REQUIRE(m.dependencies[4].source.has_value());
  CHECK(std::get<mud::GitSource>(*m.dependencies[4].source).tag == "v1.2");

  CHECK(m.dependencies[5].name == "other");
  REQUIRE(m.dependencies[5].source.has_value());
  CHECK(std::get<mud::GitSource>(*m.dependencies[5].source).branch == "main");

  CHECK(m.dependencies[6].name == "zlib");
  CHECK_FALSE(m.dependencies[6].source.has_value());
  CHECK(m.dependencies[6].version.empty());
}

TEST_CASE("manifest: the keys of the dependency table in the contract") {
  const mud::Manifest m = parse_ok(package + R"([dependencies]
fmt = { git = "https://github.com/fmtlib/fmt", options = { KEY = "value" }, targets = ["fmt::fmt"], cpp = 17 }
)");
  REQUIRE(m.dependencies.size() == 1);
  CHECK(m.dependencies[0].settings.options.at("KEY") == "value");
  CHECK(m.dependencies[0].settings.targets == Strings{"fmt::fmt"});
  CHECK(m.dependencies[0].settings.cpp == 17);
}
