// Targets in wrapped mode: wrapped.md, "Choosing the mode" and "Targets".
#include "doctest/doctest.h"

#include <filesystem>
#include <string>

#include "../util/test_support.hpp"
#include "helpers.hpp"

using namespace model_test;

namespace {

const std::string wrapped = "[cmake]\nroot = \"CMakeLists.txt\"\n";

// A CMake project with the folders the conventions would turn into targets.
const Strings project = {"CMakeLists.txt", "include/core.hpp", "src/core.cpp", "src/main.cpp",
                         "src/bin/tool.cpp", "tests/core.cpp", "build.cmake"};

} // namespace

TEST_CASE("model: wrapped mode discovers nothing without conventions") {
  const mud::Package p = resolve_ok(manifest(wrapped), project);
  CHECK(mud::is_wrapped(p));
  CHECK_FALSE(p.library);
  CHECK(p.executables.empty());
  CHECK(p.tests.empty());
  CHECK(p.script == "build.cmake");
}

TEST_CASE("model: wrapped mode takes only explicit tables, and [lib] has no defaults") {
  const mud::Package p = resolve_ok(
      manifest("[lib]\n\n[[bin]]\nname = \"tool\"\nmain = \"src/bin/tool.cpp\"\n\n" + wrapped),
      project);
  REQUIRE(p.library);
  CHECK(p.library->lib_type == mud::LibType::header_only);
  CHECK(p.library->sources.empty());
  CHECK(p.library->public_includes.empty());
  CHECK(names(p.executables) == Strings{"tool"});
  CHECK(p.tests.empty());

  const mud::Package with_sources =
      resolve_ok(manifest("[lib]\nsources = [\"src/core.cpp\"]\ninclude = [\"include\"]\n" + wrapped),
                 project);
  REQUIRE(with_sources.library);
  CHECK(with_sources.library->sources == Strings{"src/core.cpp"});
  CHECK(with_sources.library->public_includes == Strings{"include"});
}

TEST_CASE("model: wrapped mode with conventions applies them as native mode does") {
  const mud::Package p = resolve_ok(manifest(wrapped + "conventions = true\n"), project);
  REQUIRE(p.library);
  CHECK(p.library->sources == Strings{"src/core.cpp"});
  CHECK(names(p.executables) == Strings{"game", "tool"});
  CHECK(names(p.tests) == Strings{"core"});
}

TEST_CASE("model: the errors of choosing the mode") {
  const mud::Error missing = resolve_error(manifest(wrapped), {"src/main.cpp"});
  CHECK(missing.message == "the file named by `cmake.root` does not exist: `CMakeLists.txt`");

  const mud::Error mixed = resolve_error(manifest(), {"CMakeLists.txt", "src/main.cpp"});
  CHECK(mixed.message == "`CMakeLists.txt` is beside mud.toml, which has no `cmake.root`");
  CHECK(mixed.help.find("root = \"CMakeLists.txt\"") != std::string::npos);

  // A CMakeLists.txt in a subfolder is no root, and a root in a subfolder is fine.
  CHECK_FALSE(mud::is_wrapped(resolve_ok({"cmake/CMakeLists.txt", "src/main.cpp"})));
  CHECK(mud::is_wrapped(resolve_ok(manifest("[cmake]\nroot = \"cpp/CMakeLists.txt\"\n"),
                                   {"CMakeLists.txt", "cpp/CMakeLists.txt"})));
}

TEST_CASE("model: a CMake project without a manifest") {
  test::TempDir dir;
  const std::filesystem::path root = dir.path / "plain-project";
  test::put(root / "CMakeLists.txt", "project(x)\n");
  test::put(root / "src" / "main.cpp", "int main() {}\n");
  test::put(root / "build.cmake", "message(x)\n");
  auto p = mud::load_package(root);
  REQUIRE(p);
  CHECK(mud::is_wrapped(*p));
  CHECK(p->manifest.name == "plain-project");
  CHECK(p->manifest.version.empty());
  CHECK(p->manifest.cpp == 20);
  CHECK_FALSE(p->library);
  CHECK(p->executables.empty());
  CHECK_FALSE(p->script);
}
