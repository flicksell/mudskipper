// What is compiled on which system: the tables for one system, and the kinds of source file
// (manifest.md, "Tables for one system" and "Source files").
#include "doctest/doctest.h"

#include <string>

#include "helpers.hpp"

using namespace model_test;

namespace {

mud::Result<mud::Package> resolve_on(const std::string& system, const std::string& rest,
                                     const Strings& files) {
  auto manifest = mud::parse_manifest("[package]\nname = \"game\"\nversion = \"0.1.0\"\n" + rest,
                                      "mud.toml", system);
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  return mud::resolve_package(*manifest, files, system);
}

mud::Package on(const std::string& system, const std::string& rest, const Strings& files) {
  auto package = resolve_on(system, rest, files);
  REQUIRE_MESSAGE(package.has_value(), (package ? std::string() : package.error().message));
  return *package;
}

} // namespace

TEST_CASE("model: a file that a system's table names is left out on the others") {
  const Strings files = {"src/a.cc", "src/main.cc", "src/pipe-posix.cc", "src/pipe-win32.cc",
                         "windows/getopt.c"};
  for (const std::string sources : {"", "[lib]\nsources = [\"src/*.cc\"]\n"}) {
    const std::string text = sources +
                             "[lib.windows]\nsources = [\"src/*-win32.cc\", \"windows/*.c\"]\n"
                             "[lib.unix]\nsources = [\"src/*-posix.cc\"]\n"
                             "[[bin]]\nname = \"game\"\nmain = \"src/main.cc\"\n";
    CHECK(on("windows", text, files).library->sources ==
          Strings{"src/a.cc", "src/pipe-win32.cc", "windows/getopt.c"});
    CHECK(on("macos", text, files).library->sources == Strings{"src/a.cc", "src/pipe-posix.cc"});
    CHECK(on("linux", text, files).library->sources == Strings{"src/a.cc", "src/pipe-posix.cc"});
  }
}

TEST_CASE("model: a file that two tables name is on both systems") {
  const std::string text = "[lib.windows]\nsources = [\"src/x.cpp\"]\n"
                           "[lib.linux]\nsources = [\"src/x.cpp\"]\n";
  const Strings files = {"src/a.cpp", "src/x.cpp"};
  CHECK(on("windows", text, files).library->sources == files);
  CHECK(on("linux", text, files).library->sources == files);
  CHECK(on("macos", text, files).library->sources == Strings{"src/a.cpp"});
}

TEST_CASE("model: a program's file for one system is in no target on the others") {
  const Strings files = {"src/a.cpp", "src/console.cpp", "src/main.cpp"};
  const std::string text = "[[bin]]\nname = \"game\"\nmain = \"src/main.cpp\"\n"
                           "[bin.windows]\nsources = [\"src/console.cpp\"]\n";
  const mud::Package windows = on("windows", text, files);
  CHECK(windows.executables[0].sources == Strings{"src/console.cpp", "src/main.cpp"});
  CHECK(windows.library->sources == Strings{"src/a.cpp"});
  const mud::Package linux = on("linux", text, files);
  CHECK(linux.executables[0].sources == Strings{"src/main.cpp"});
  CHECK(linux.library->sources == Strings{"src/a.cpp"});
}

TEST_CASE("model: a misspelt file in a system's table is an error on every system") {
  for (const char* system : {"windows", "macos", "linux"}) {
    const auto package = resolve_on(system, "[lib.windows]\nsources = [\"src/w.cpp\"]\n",
                                    {"src/a.cpp"});
    REQUIRE_FALSE(package.has_value());
    CHECK(package.error().message == "`sources` of [lib.windows] matches no source file: `src/w.cpp`");
  }
}

TEST_CASE("model: the kinds of source that one system has") {
  const Strings files = {"src/a.cpp",    "src/bin/tool.cpp", "src/icon.rc",  "src/main.cpp",
                         "src/odd.s",    "src/sum.S",        "src/sum.asm",  "src/utf8.manifest",
                         "src/view.m",   "src/window.mm",    "tests/gui.mm", "tests/sum.cpp"};
  for (const std::string sources : {"", "[lib]\nsources = [\"src/*\"]\n"}) {
    const mud::Package windows = on("windows", sources, files);
    CHECK(windows.library->sources == (sources.empty() ? Strings{"src/a.cpp", "src/sum.asm"}
                                                       : Strings{"src/a.cpp", "src/sum.asm"}));
    // The linker takes no resource out of a static library.
    CHECK(windows.executables[0].sources ==
          Strings{"src/icon.rc", "src/main.cpp", "src/utf8.manifest"});
    CHECK(windows.executables[1].sources ==
          Strings{"src/bin/tool.cpp", "src/icon.rc", "src/utf8.manifest"});
    CHECK(names(windows.tests) == Strings{"sum"});
    CHECK(windows.tests[0].sources == Strings{"tests/sum.cpp"});

    const mud::Package mac = on("macos", sources, files);
    CHECK(mac.library->sources == Strings{"src/a.cpp", "src/sum.S", "src/view.m", "src/window.mm"});
    CHECK(mac.executables[0].sources == Strings{"src/main.cpp"});
    CHECK(names(mac.tests) == Strings{"gui", "sum"});

    const mud::Package linux = on("linux", sources, files);
    CHECK(linux.library->sources == Strings{"src/a.cpp", "src/sum.S"});
    CHECK(names(linux.tests) == Strings{"sum"});
  }
}

TEST_CASE("model: a resource file is a DLL's own, and no reason for a library") {
  const Strings files = {"src/icon.rc", "src/main.cpp"};
  CHECK_FALSE(on("windows", "", files).library.has_value());
  CHECK(on("windows", "", files).executables[0].sources == files);
  const mud::Package shared = on("windows", "[lib]\ntype = \"shared\"\n",
                                 {"src/a.cpp", "src/main.cpp", "src/version.rc"});
  CHECK(shared.library->sources == Strings{"src/a.cpp", "src/version.rc"});
  CHECK(shared.executables[0].sources == Strings{"src/main.cpp"});
  // One that a program names is that program's alone.
  const mud::Package named = on("windows",
                                "[[bin]]\nname = \"a\"\nmain = \"src/main.cpp\"\n"
                                "sources = [\"src/icon.rc\"]\n"
                                "[[bin]]\nname = \"b\"\nmain = \"b.cpp\"\n",
                                {"b.cpp", "src/icon.rc", "src/main.cpp"});
  CHECK(named.executables[0].sources == files);
  CHECK(named.executables[1].sources == Strings{"b.cpp"});
}

TEST_CASE("model: src/main.mm is the program on macOS") {
  const Strings files = {"src/main.mm", "tests/a.cpp"};
  CHECK(names(on("macos", "", files).executables) == Strings{"game"});
  CHECK(on("linux", "", files).executables.empty());
  const auto named = resolve_on("linux", "[[bin]]\nname = \"a\"\nmain = \"src/main.mm\"\n", files);
  REQUIRE_FALSE(named.has_value());
  CHECK(named.error().message.find("compiled on macOS only") != std::string::npos);
}
