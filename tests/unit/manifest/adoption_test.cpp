// [cmake] from-machine, pkg-config-from-machine and toolchain, and the edit `mud add` makes to
// the first two.
#include "doctest/doctest.h"

#include <string>
#include <vector>

#include "helpers.hpp"

using namespace manifest_test;

namespace {

std::string wrapped(const std::string& lines, const std::string& rest = "") {
  return package + "\n[cmake]\nroot = \"CMakeLists.txt\"\n" + lines + rest;
}

} // namespace

TEST_CASE("manifest adoption: the keys are read as written") {
  const mud::Manifest m = parse_ok(wrapped(
      "from-machine = [\"Qt6*\", \"CURL\"]\npkg-config-from-machine = [\"gtk+-3.0\"]\n"
      "toolchain = \"$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake\"\n"));
  CHECK(m.from_machine == std::vector<std::string>{"Qt6*", "CURL"});
  CHECK(m.pkg_config_from_machine == std::vector<std::string>{"gtk+-3.0"});
  REQUIRE(m.toolchain);
  CHECK(*m.toolchain == "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake");

  const mud::Manifest none = parse_ok(wrapped(""));
  CHECK(none.from_machine.empty());
  CHECK(none.pkg_config_from_machine.empty());
  CHECK_FALSE(none.toolchain);

  for (const char* toolchain : {"build/conan_toolchain.cmake", "/opt/tc.cmake", "C:/tc.cmake",
                                "$env{X}", "$env{TC_1}/a/b.cmake"}) {
    CAPTURE(toolchain);
    CHECK(*parse_ok(wrapped(std::string("toolchain = \"") + toolchain + "\"\n")).toolchain ==
          toolchain);
  }
}

TEST_CASE("manifest adoption: `*` in from-machine makes the build an open one") {
  CHECK(mud::is_open(parse_ok(wrapped("from-machine = [\"*\"]\n"))));
  CHECK_FALSE(mud::is_open(parse_ok(wrapped(""))));
  CHECK_FALSE(mud::is_open(parse_ok(wrapped("from-machine = [\"Qt6*\", \"CURL\"]\n"))));
  // A library of [dependencies] beside it is what `mud add` writes first.
  const mud::Manifest both =
      parse_ok(wrapped("from-machine = [\"*\"]\n", "\n[dependencies]\nfmt = \"1.0.0\"\n"));
  CHECK(mud::is_open(both));
  CHECK(both.dependencies.size() == 1);
}

TEST_CASE("manifest adoption: invalid entries are errors") {
  CHECK(has(message(wrapped("from-machine = [\"*\", \"*\"]\n")), "lists `*` twice"));
  CHECK(has(message(wrapped("pkg-config-from-machine = [\"*\"]\n")), "every module"));
  CHECK(has(message(wrapped("from-machine = [\"has space\"]\n")), "invalid CMake package name"));
  CHECK(has(message(wrapped("from-machine = [\"Qt*6\"]\n")), "invalid CMake package name"));
  CHECK(has(message(wrapped("from-machine = [\"CURL\", \"CURL\"]\n")), "lists `CURL` twice"));
  CHECK(has(message(wrapped("from-machine = \"CURL\"\n")), "from-machine"));

  for (const char* bad : {"", "a\\\\b.cmake", "$<CONFIG>.cmake", "${X}/a.cmake",
                          "$env{}/a.cmake", "$env{X}a.cmake", "$env{1X}"}) {
    CAPTURE(bad);
    const mud::Error error = parse_error(wrapped(std::string("toolchain = \"") + bad + "\"\n"));
    CHECK(has(error.message, "cmake.toolchain"));
    CHECK(has(error.help, "vcpkg.cmake"));
  }
}

TEST_CASE("manifest adoption: without a CMakeLists.txt the keys are for build.cmake") {
  const mud::Manifest manifest = parse_ok(
      package + "\n[cmake]\nfrom-machine = [\"A\"]\npkg-config-from-machine = [\"a\"]\n"
                "variables-from-machine = [\"V\"]\nenvironment = [\"WORD\"]\n");
  CHECK_FALSE(manifest.root);
  CHECK(manifest.from_machine == std::vector<std::string>{"A"});
  CHECK(manifest.pkg_config_from_machine == std::vector<std::string>{"a"});
  CHECK(manifest.variables_from_machine == std::vector<std::string>{"V"});
  CHECK(manifest.environment == std::vector<std::string>{"WORD"});
  CHECK_FALSE(mud::is_open(manifest));
  CHECK(mud::is_open(parse_ok(package + "\n[cmake]\nfrom-machine = [\"*\"]\n")));
  // Every project may be built for another system.
  CHECK(parse_ok(package + "\n[cmake]\ntoolchain = \"tc.cmake\"\n").toolchain == "tc.cmake");
}

TEST_CASE("manifest adoption: a name both left to the machine and a dependency is an error") {
  const std::string deps = "\n[dependencies]\nfmt = \"10\"\ncurl = { version = \"8\", find = "
                           "[\"CURL\"] }\n";
  const mud::Error by_name = parse_error(wrapped("from-machine = [\"FMT\"]\n", deps));
  CHECK(has(by_name.message, "`FMT` is in both [cmake] from-machine and [dependencies] (as `fmt`)"));
  CHECK(has(by_name.help, "remove it from `from-machine`"));
  CHECK(has(message(wrapped("from-machine = [\"CURL\"]\n", deps)), "(as `curl`)"));
  // A pattern may cover a dependency's name: the store answers it first.
  CHECK(parse_ok(wrapped("from-machine = [\"f*\"]\n", deps)).from_machine.size() == 1);
}

TEST_CASE("manifest adoption: patterns") {
  CHECK(mud::machine_pattern_matches("Qt6*", "Qt6Widgets"));
  CHECK(mud::machine_pattern_matches("Qt6*", "Qt6"));
  CHECK_FALSE(mud::machine_pattern_matches("Qt6*", "qt6widgets"));
  CHECK(mud::machine_pattern_matches("CURL", "CURL"));
  CHECK_FALSE(mud::machine_pattern_matches("CURL", "CURLX"));
  CHECK_FALSE(mud::machine_pattern_matches("Qt6*", "Qt5Core"));
}

TEST_CASE("manifest adoption: without_machine_entries removes exactly the named entries") {
  const std::string text = wrapped("# kept\nfrom-machine = [\"A\", \"B\", \"C\"]  # trailing\n");
  auto edited = mud::without_machine_entries(text, "from-machine", {"B"});
  REQUIRE(edited.has_value());
  CHECK(has(*edited, "from-machine = [\"A\", \"C\"]  # trailing\n"));
  CHECK(has(*edited, "# kept\n"));

  edited = mud::without_machine_entries(text, "from-machine", {"C"});
  REQUIRE(edited.has_value());
  CHECK(has(*edited, "from-machine = [\"A\", \"B\"]"));

  edited = mud::without_machine_entries(text, "from-machine", {"A", "B", "C"});
  REQUIRE(edited.has_value());
  CHECK(parse_ok(*edited).from_machine.empty());

  const std::string lines = wrapped("pkg-config-from-machine = [\n  \"x11\",\n  \"gtk+-3.0\",\n]\n");
  edited = mud::without_machine_entries(lines, "pkg-config-from-machine", {"gtk+-3.0"});
  REQUIRE(edited.has_value());
  CHECK(has(*edited, "pkg-config-from-machine = [\n  \"x11\",\n]\n"));
  CHECK(parse_ok(*edited).pkg_config_from_machine == std::vector<std::string>{"x11"});

  // Nothing to remove: the text is unchanged.
  edited = mud::without_machine_entries(text, "from-machine", {"Z"});
  REQUIRE(edited.has_value());
  CHECK(*edited == text);
}

TEST_CASE("manifest adoption: with_machine_entries puts back what was removed") {
  const std::string line = "from-machine = [\"A\", \"B\", \"C\"]  # trailing\n";
  for (const std::string& text :
       {wrapped("# kept\n" + line), wrapped("from-machine = [\"B\"]\n"),
        wrapped("from-machine = [\"A\", \"B\"]\n"), wrapped("from-machine = [\"B\", \"C\"]\n")}) {
    CAPTURE(text);
    const auto without = mud::without_machine_entries(text, "from-machine", {"B"});
    REQUIRE(without.has_value());
    CHECK(*without != text);
    const auto again = mud::with_machine_entries(*without, "from-machine", {"B"});
    REQUIRE(again.has_value());
    CHECK(*again == text);
    // One that is there is left.
    CHECK(mud::with_machine_entries(text, "from-machine", {"B"}).value_or("") == text);
  }
  const std::string lines = wrapped("pkg-config-from-machine = [\n  \"x11\",  # one\n]\n");
  for (const char* name : {"abc", "zlib"}) {
    const auto edited = mud::with_machine_entries(lines, "pkg-config-from-machine", {name});
    REQUIRE(edited.has_value());
    CHECK(parse_ok(*edited).pkg_config_from_machine.size() == 2);
    CHECK(has(*edited, "# one\n"));
  }
  // The line was taken out since.
  const auto made = mud::with_machine_entries(wrapped("# kept\n"), "from-machine", {"A"});
  REQUIRE(made.has_value());
  CHECK(parse_ok(*made).from_machine == std::vector<std::string>{"A"});
  CHECK(has(*made, "# kept\n"));
}

TEST_CASE("manifest adoption: variables-from-machine") {
  CHECK(parse_ok(wrapped("variables-from-machine = [\"LIBMAD_*\", \"OPENAL_INCLUDE_DIR\"]\n"))
            .variables_from_machine ==
        std::vector<std::string>{"LIBMAD_*", "OPENAL_INCLUDE_DIR"});
  CHECK(has(message(wrapped("variables-from-machine = [\"*\"]\n")), "every variable"));
  CHECK(has(message(wrapped("variables-from-machine = [\"A-B\"]\n")), "invalid CMake variable"));
  CHECK(has(message(wrapped("variables-from-machine = [\"1A\"]\n")), "invalid CMake variable"));
}

TEST_CASE("manifest adoption: environment names variables for the build's programs only") {
  CHECK(parse_ok(wrapped("environment = [\"XML_CATALOG_FILES\"]\n")).environment ==
        std::vector<std::string>{"XML_CATALOG_FILES"});
  for (const char* searching : {"PATH", "CFLAGS", "OPENSSL_ROOT_DIR", "PKG_CONFIG_PATH",
                                "CMAKE_PREFIX_PATH", "MUD_HOME", "Qt6_DIR", "LD_LIBRARY_PATH"}) {
    CAPTURE(searching);
    const mud::Error error =
        parse_error(wrapped(std::string("environment = [\"") + searching + "\"]\n"));
    CHECK(has(error.message, "cannot pass"));
    CHECK(has(error.help, "from-machine"));
  }
  CHECK(has(message(wrapped("environment = [\"A B\"]\n")), "invalid variable name"));
  CHECK(has(message(wrapped("environment = [\"X\", \"X\"]\n")), "twice"));
}
