// What only [[test]] has, patterns in `main` and in `sources`, and include folders
// (manifest.md, "Tests" and "Include directories").
#include "doctest/doctest.h"

#include <string>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {
using Strings = std::vector<std::string>;
}

TEST_CASE("manifest: a test with arguments, a folder, and one that is a script") {
  const mud::Manifest m = parse_ok(package + R"(
[[test]]
name = "falcon"
main = "tests/tokens.cpp"
include = ["tests/support"]
args = ["models/falcon.gguf", ""]
folder = "./tests/data/"
[[test]]
name = "spec"
script = ["python3", "tests/spec.py", "--program", "{bin.game}"]
[[test]]
main = "checks/*.cpp"
folder = "."
)");
  REQUIRE(m.tests.size() == 3);
  CHECK(m.tests[0].args == Strings{"models/falcon.gguf", ""});
  CHECK(m.tests[0].folder == "tests/data");
  CHECK(m.tests[0].include == Strings{"tests/support"});
  CHECK(m.tests[1].script == Strings{"python3", "tests/spec.py", "--program", "{bin.game}"});
  CHECK(m.tests[1].main.empty());
  CHECK(m.tests[2].name.empty());
  CHECK(m.tests[2].main == "checks/*.cpp");
  CHECK(m.tests[2].folder.empty());
}

TEST_CASE("manifest: what does not go together in a test") {
  const auto message = [](const std::string& rest) { return parse_error(package + rest).message; };
  CHECK(message("[[test]]\nname = \"s\"\nscript = [\"sh\"]\nmain = \"a.cpp\"\n") ==
        "mud.toml:7: `test.main` does not go with `test.script`");
  CHECK(message("[[test]]\nname = \"s\"\nscript = [\"sh\"]\nargs = [\"x\"]\n") ==
        "mud.toml:7: `test.args` does not go with `test.script`");
  CHECK(message("[[test]]\nname = \"s\"\nscript = []\n") ==
        "mud.toml:6: `test.script` names no program");
  CHECK(message("[[test]]\nname = \"s\"\nmain = \"tests/*.cpp\"\n") ==
        "mud.toml:5: `test.name` does not go with a pattern in `main`");
  CHECK(message("[[test]]\nmain = \"tests/a.cpp\"\n") ==
        "mud.toml:4: missing required key `test.name`");
  CHECK(message("[[test]]\nname = \"s\"\n") == "mud.toml:4: missing required key `test.main`");
  CHECK(message("[[test]]\nname = \"s\"\nmain = \"a.cpp\"\nargs = [\"$<X>\"]\n") ==
        "mud.toml:7: `test.args` contains `$<`, which CMake would read as a generator expression: "
        "`$<X>`");
  CHECK(message("[[test]]\nname = \"s\"\nmain = \"a.cpp\"\nfolder = \"../x\"\n") ==
        "mud.toml:7: `test.folder` must stay inside the project: `../x`");
  for (const char* key : {"args = [\"x\"]", "folder = \"x\"", "script = [\"x\"]"}) {
    CHECK(message("[[bin]]\nname = \"s\"\nmain = \"a.cpp\"\n" + std::string(key) + "\n")
              .find("mud.toml:7: unknown key `") == 0);
  }
}

TEST_CASE("manifest: patterns that leave files out keep the rules of paths") {
  const mud::Manifest m =
      parse_ok(package + "[lib]\nsources = [\"!./src//x/../*_fuzzer.cpp\"]\n"
                         "private-include = [\"third_party/stb\"]\n");
  CHECK(m.lib->sources == Strings{"!src/*_fuzzer.cpp"});
  CHECK(m.lib->private_include == Strings{"third_party/stb"});
  CHECK(parse_error(package + "[lib]\nsources = [\"!../x.cpp\"]\n").message ==
        "mud.toml:5: `lib.sources` must stay inside the project: `../x.cpp`");
}
