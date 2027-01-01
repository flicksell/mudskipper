// `#include <x.h>` for a header of the project's own (manifest.md, "Include directories").
#include "doctest/doctest.h"

#include <map>
#include <string>

#include "helpers.hpp"
#include "model/own_includes.hpp"

using namespace model_test;

namespace {

mud::Package found_in(const std::map<std::string, std::string>& texts, const std::string& rest = "") {
  Strings files;
  for (const auto& [file, text] : texts) files.push_back(file);
  mud::Package package = resolve_ok(manifest(rest), files);
  mud::find_own_includes(package, files, [&](const std::string& file) { return texts.at(file); });
  return package;
}

std::string warning_of(const mud::Package& package) {
  return mud::own_includes_warning({{".", &package}});
}

const std::string program = "int main() {}\n";

} // namespace

TEST_CASE("own includes: in quotes, of the system, or of a library") {
  const mud::Package p = found_in({{"src/main.cpp", "#include \"util.h\"\n#include <vector>\n#include <fmt/core.h>\n" + program},
                                   {"src/util.h", "// #include <util.h>\nint a = b < c; int d = e > f;\n"}});
  CHECK(p.angled.empty());
  CHECK(warning_of(p).empty());
  CHECK(mud::read_from_files(p).empty());
}

TEST_CASE("own includes: every line that looks a header up, and the first is named") {
  const mud::Package p = found_in({{"src/app.cpp", "\n\n  #  include <util.h>\n"},
                                   {"src/net/http.hpp", "#if __has_include(<net/config.h>)\n#endif\n"},
                                   {"src/net/config.h", "#define UTIL <Util.h>\n"},
                                   {"src/main.cpp", program},
                                   {"src/util.h", ""}});
  REQUIRE(p.angled.size() == 3);
  CHECK(p.angled[1].header == "src/util.h"); // as macOS and Windows find it
  CHECK(warning_of(p) == "src/app.cpp:3 includes `<util.h>`, which is this project's own `src/util.h`: "
                         "write `\"util.h\"`; the same in 2 more places");
  CHECK(mud::read_from_files(p) == "<src>\n");
}

TEST_CASE("own includes: a header that is called as the system's") {
  // Written in quotes somewhere, so with < > the system's is meant.
  CHECK(found_in({{"src/main.cpp", "#ifdef _WIN32\n#include \"getopt.h\"\n#else\n#include <getopt.h>\n#endif\n" + program},
                  {"src/getopt.h", ""}})
            .angled.empty());
  // Never in quotes, or not a header of each system: it was the project's, and stays so.
  for (const std::string quoted : {"", "#include \"io.h\"\n"}) {
    const std::string name = quoted.empty() ? "search.h" : "io.h";
    const mud::Package p = found_in({{"src/main.cpp", "#include <" + name + ">\n" + quoted + program},
                                     {"src/" + name, ""}});
    CHECK(warning_of(p) == "src/main.cpp:1 includes `<" + name + ">`, which is this project's own `src/" + name +
                               "` and not the system's: write `\"" + name +
                               "\"`, or give the file another name if you mean the system's");
  }
  CHECK(found_in({{"src/main.cpp", "#include <version>\n" + program}, {"src/version", "1.0\n"}}).angled.empty());
}

TEST_CASE("own includes: with one that hides the system's") {
  const mud::Package p = found_in({{"src/main.cpp", "#include <util.h>\n#include \"signal.h\"\n" + program},
                                   {"src/signal.h", ""}, {"src/util.h", ""}, {"src/net/time.h", ""}});
  CHECK(p.hiding == Strings{"src/signal.h"});
  CHECK(warning_of(p) == "src/main.cpp:1 includes `<util.h>`, which is this project's own `src/util.h`: write "
                         "`\"util.h\"`. Until then `<...>` looks in the project first, and `src/signal.h` may be "
                         "taken for the system's header of that name");
}

TEST_CASE("own includes: folders that mud.toml names are for both forms") {
  const std::map<std::string, std::string> files = {
      {"src/a.cpp", "#include <util.h>\n"}, {"src/main.cpp", "#include <util.h>\n" + program}, {"src/util.h", ""}};
  CHECK(found_in(files, "[lib]\ninclude = [\"src\"]\n").angled.empty());
  CHECK(found_in(files, "[lib]\nprivate-include = [\"src\"]\n[[bin]]\nname = \"game\"\nmain = \"src/main.cpp\"\n"
                        "include = [\"src\"]\n")
            .angled.empty());
  const mud::Package p = found_in(files, "[lib]\nprivate-include = [\"src\"]\n");
  REQUIRE(p.angled.size() == 1); // the program has none
  CHECK(p.angled[0].file == "src/main.cpp");
  // include/ has one of that name, which the library found first and the program second.
  auto both = files;
  both["include/util.h"] = "";
  REQUIRE(found_in(both).angled.size() == 1);
  CHECK(found_in(both).angled[0].file == "src/main.cpp");
}

TEST_CASE("own includes: of tests/, in tests alone, and in a workspace") {
  const mud::Package p = found_in({{"src/a.cpp", "#include <check.h>\n"}, {"tests/check.h", ""},
                                   {"tests/t.cpp", "#include <check.h>\n" + program}});
  REQUIRE(p.angled.size() == 1);
  CHECK(p.angled[0].header == "tests/check.h");
  const mud::Package none = found_in({{"src/main.cpp", program}});
  CHECK(mud::own_includes_warning({{"one", &none}, {"apps/two", &p}, {"three", &p}}) ==
        "apps/two/tests/t.cpp:1 includes `<check.h>`, which is this project's own `apps/two/tests/check.h`: "
        "write `\"check.h\"`; the same in 1 more place");
}
