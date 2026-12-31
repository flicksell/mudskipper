// Golden tests for gen: a hand-built Package per case under tests/golden/, compared byte for
// byte with expected/CMakeLists.txt. MUD_UPDATE_GOLDEN=1 rewrites the expected files.
// The Packages mirror what model resolves from each case's project/ folder.
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "doctest/doctest.h"
#include "gen/gen.hpp"

namespace {

using mud::LibType;
using mud::Package;
using mud::Target;
using mud::TargetKind;
using mud::Warnings;
using Paths = std::vector<std::string>;

Target library(const std::string& name, LibType type, Paths sources,
               Paths public_includes = {"include"}) {
  Target target;
  target.kind = TargetKind::library;
  target.name = name;
  target.cmake_name = name;
  target.lib_type = type;
  target.sources = std::move(sources);
  target.public_includes = std::move(public_includes);
  target.private_includes = {"src"};
  return target;
}

Target executable(const std::string& name, Paths sources) {
  Target target;
  target.kind = TargetKind::executable;
  target.name = name;
  target.cmake_name = "bin_" + name;
  target.sources = std::move(sources);
  target.private_includes = {"src"};
  return target;
}

Target test_target(const std::string& name, Paths sources) {
  Target target;
  target.kind = TargetKind::test;
  target.name = name;
  target.cmake_name = "test_" + name;
  target.sources = std::move(sources);
  target.private_includes = {"src", "tests"};
  return target;
}

Package package(const std::string& name, const std::string& version, int cpp = 20) {
  Package result;
  result.manifest.name = name;
  result.manifest.version = version;
  result.manifest.cpp = cpp;
  return result;
}

void check_golden(const std::string& name, const Package& package) {
  const auto path =
      std::filesystem::path(MUD_TEST_DATA_DIR) / "golden" / name / "expected" / "CMakeLists.txt";
  const mud::Generated generated = mud::generate(package);
  REQUIRE(generated.files.size() == (package.script ? 2 : 1)); // src/gen/mud-sources.cmake
  const std::string& actual = generated.files.at("CMakeLists.txt");

  if (std::getenv("MUD_UPDATE_GOLDEN") != nullptr) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << actual;
  }
  std::ifstream file(path, std::ios::binary);
  REQUIRE_MESSAGE(file, "missing " << path.string());
  const std::string expected{std::istreambuf_iterator<char>(file), {}};
  CHECK(actual == expected);
}

} // namespace

TEST_CASE("golden: app-lib-test") {
  Package p = package("game", "0.1.0", 23);
  p.library = library("game", LibType::static_lib, {"src/physics.cpp", "src/world.cpp"});
  p.executables = {executable("game", {"src/main.cpp"})};
  p.tests = {test_target("world", {"tests/world.cpp"})};
  p.script = "build.cmake";
  check_golden("app-lib-test", p);
}

TEST_CASE("golden: static-lib-only") {
  Package p = package("mathlib", "0.3.0", 17);
  p.library =
      library("mathlib", LibType::static_lib, {"src/detail/helpers.cpp", "src/math.cpp"});
  check_golden("static-lib-only", p);
}

TEST_CASE("golden: shared-lib") {
  Package p = package("greet", "1.2.0");
  p.manifest.lib = mud::LibSpec{LibType::shared_lib, {}, {}, {"GREET_SHARED=1"}};
  p.library = library("greet", LibType::shared_lib, {"src/greet.cpp"});
  p.library->public_defines = {"GREET_SHARED=1"};
  p.executables = {executable("greet", {"src/main.cpp"})};
  p.tests = {test_target("hello", {"tests/hello.cpp"})};
  check_golden("shared-lib", p);
}

TEST_CASE("golden: header-only") {
  Package p = package("vec", "0.1.0");
  p.manifest.defines = {"VEC_CHECKED"};
  p.manifest.warnings = Warnings::all;
  p.manifest.warnings_as_errors = true;
  p.manifest.lib = mud::LibSpec{{}, {}, {}, {"VEC_DIM=3"}};
  p.library = library("vec", LibType::header_only, {});
  p.library->public_defines = {"VEC_DIM=3"};
  p.tests = {test_target("dim", {"tests/dim.cpp"}), test_target("dot", {"tests/dot.cpp"})};
  check_golden("header-only", p);
}

TEST_CASE("golden: exe-only") {
  Package p = package("hello", "0.0.1");
  p.manifest.warnings = Warnings::none;
  p.executables = {executable("hello", {"src/main.cpp"})};
  check_golden("exe-only", p);
}

TEST_CASE("golden: multi-bin") {
  Package p = package("tools", "0.2.0");
  p.library = library("tools", LibType::static_lib, {"src/common.cpp"});
  p.executables = {executable("alpha", {"src/bin/alpha.cpp"}),
                   executable("beta", {"src/bin/beta.cpp"}),
                   executable("tools", {"src/main.cpp"})};
  check_golden("multi-bin", p);
}

TEST_CASE("golden: explicit-tests") {
  Package p = package("calc", "0.1.0");
  p.manifest.tests = {{"mul", "tests/mul.cpp", {"tests/support/*.cpp"}},
                      {"add", "tests/add.cpp", {}}};
  p.library = library("calc", LibType::static_lib, {"src/calc.cpp"});
  p.tests = {test_target("add", {"tests/add.cpp"}),
             test_target("mul", {"tests/mul.cpp", "tests/support/expected.cpp"})};
  check_golden("explicit-tests", p);
}

TEST_CASE("golden: c-mixed") {
  Package p = package("mixed", "0.1.0");
  p.manifest.c = 11;
  p.library = library("mixed", LibType::static_lib, {"src/checksum.c"});
  p.executables = {executable("mixed", {"src/main.cpp"})};
  p.tests = {test_target("sum", {"tests/sum.c"})};
  check_golden("c-mixed", p);
}

TEST_CASE("golden: c-only") {
  Package p = package("cee", "0.1.0");
  p.manifest.c = 17;
  p.manifest.warnings_as_errors = true;
  p.library = library("cee", LibType::static_lib, {"src/util.c"});
  p.executables = {executable("cee", {"src/main.c"})};
  p.tests = {test_target("twice", {"tests/twice.c"})};
  check_golden("c-only", p);
}

TEST_CASE("golden: build-defines") {
  Package p = package("flags", "0.1.0");
  p.manifest.defines = {"APP_MODE=2", "APP_NAME=\"flags app\"", "APP_FLAG"};
  p.manifest.warnings = Warnings::all;
  p.manifest.warnings_as_errors = true;
  p.executables = {executable("flags", {"src/main.cpp"})};
  p.tests = {test_target("defines", {"tests/defines.cpp"})};
  check_golden("build-defines", p);
}

TEST_CASE("golden: prerelease-script") {
  Package p = package("beta", "2.0.0-rc.1");
  p.manifest.script = "cmake/extra.cmake";
  p.executables = {executable("beta", {"src/main.cpp"})};
  p.tests = {test_target("version", {"tests/version.cpp"})};
  p.script = "cmake/extra.cmake";
  check_golden("prerelease-script", p);
}

TEST_CASE("golden: special-paths") {
  Package p = package("odd-paths", "0.1.0");
  p.manifest.defines = {R"(ODD_TEXT="say \"hi\"; pay $5 (or so) \\ done ${HOME}")"};
  p.manifest.lib = mud::LibSpec{{}, {}, Paths{"public headers"}, {}};
  p.manifest.script = "cmake (extra)/odd;script $x.cmake";
  p.library = library("odd-paths", LibType::static_lib,
                      {"src/${NOT_A_VAR}.cpp", "src/dollar$sign.cpp", "src/my file (1).cpp",
                       "src/semi;colon.cpp"},
                      {"public headers"});
  p.executables = {executable("odd-paths", {"src/main.cpp"})};
  p.tests = {test_target("strings", {"tests/strings.cpp"})};
  p.script = "cmake (extra)/odd;script $x.cmake";
  check_golden("special-paths", p);
}
