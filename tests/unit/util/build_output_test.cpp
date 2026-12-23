#include "doctest/doctest.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

#include "test_support.hpp"
#include "util/build_output.hpp"

namespace {

// What `text`, Ninja's output, shows, given in pieces of `size` bytes.
std::string shown(std::string_view text, std::size_t size = 1000,
                  mud::BuildOutputOptions options = {}) {
  options.root = "/work/app";
  options.started = [] { std::fputs("BUILDING\n", stderr); };
  return test::capture_fd(STDERR_FILENO, [&] {
    mud::BuildOutput output(options);
    for (std::size_t at = 0; at < text.size(); at += size) {
      output.write(text.substr(at, size));
    }
    output.finish();
  });
}

} // namespace

TEST_CASE("Ninja's output: steps with short names, and what they print") {
  const std::string_view text = "[1/2] Building CXX object CMakeFiles/app.dir/src/a.cpp.o\n"
                                "src/a.cpp:1: warning: old\n"
                                "\n"
                                "[2/2] Linking CXX executable app\n";
  const std::string expected = "BUILDING\n"
                               "[1/2] Building CXX object src/a.cpp.o\n"
                               "src/a.cpp:1: warning: old\n"
                               "\n"
                               "[2/2] Linking CXX executable app\n";
  CHECK(shown(text) == expected);
  CHECK(shown(text, 1) == expected);
  CHECK(shown(text, 7) == expected);
}

TEST_CASE("Ninja's output: nothing when there was nothing to do") {
  CHECK(shown("ninja: no work to do.\n") == "");
  CHECK(shown("") == "");
}

TEST_CASE("Ninja's output: a failed step by its name, without its command") {
  const std::string_view text = "[1/2] Building CXX object CMakeFiles/app.dir/src/a.cpp.o\n"
                                "FAILED: [code=1] CMakeFiles/app.dir/src/a.cpp.o \n"
                                "/usr/bin/c++ -DX -c /work/app/src/a.cpp\n"
                                "src/a.cpp:1: error: no\n"
                                "ninja: build stopped: subcommand failed.\n";
  const std::string expected = "BUILDING\n"
                               "[1/2] Building CXX object src/a.cpp.o\n"
                               "FAILED: src/a.cpp.o\n"
                               "src/a.cpp:1: error: no\n";
  CHECK(shown(text) == expected);
  CHECK(shown(text, 1) == expected);
}

TEST_CASE("Ninja's output: the command of a step that failed without a word") {
  CHECK(shown("[1/1] Generating x\nFAILED: [code=1] x \n/bin/false\n"
              "ninja: build stopped: subcommand failed.\n") ==
        "BUILDING\n[1/1] Generating x\nFAILED: x\n/bin/false\n");
  CHECK(shown("FAILED: x \n/bin/false\n") == "BUILDING\nFAILED: x\n/bin/false\n");
}

TEST_CASE("Ninja's output: an error of Ninja's own is shown") {
  CHECK(shown("ninja: error: loading 'build.ninja': No such file or directory\n") ==
        "BUILDING\nninja: error: loading 'build.ninja': No such file or directory\n");
}

TEST_CASE("Ninja's output: everything as it comes when all is asked for") {
  mud::BuildOutputOptions options;
  options.everything = true;
  const std::string text = "[1/1] /usr/bin/c++ -c a.cpp -o CMakeFiles/app.dir/a.cpp.o\n"
                           "FAILED: [code=1] CMakeFiles/app.dir/a.cpp.o \ncommand\nerror\n";
  CHECK(shown(text, 1000, options) == "BUILDING\n" + text);
}

TEST_CASE("Ninja's output on a terminal: a failure in red, and a question without a line end") {
  mud::BuildOutputOptions options;
  options.terminal = true;
  CHECK(shown("\r[1/2] Building CXX object CMakeFiles/app.dir/a.cpp.o\x1b[K\n"
              "\x1b[31mFAILED: [code=1] \x1b[0mCMakeFiles/app.dir/a.cpp.o \ncommand\n"
              "a.cpp: error\n",
              1000, options) == "BUILDING\nFAILED: a.cpp.o\na.cpp: error\n");
  CHECK(shown("\r[1/1] Asking\x1b[K\nname? ", 1, options) ==
        "BUILDING\n[1/1] Asking\nname? \n");
}

TEST_CASE("text without its colours") {
  CHECK(mud::without_colour("\x1b[31mFAILED: \x1b[0ma.o \x1b[01;31m\x1b[Kerror\x1b[m") ==
        "FAILED: a.o error");
  CHECK(mud::without_colour("plain [1/2]") == "plain [1/2]");
  CHECK(mud::without_colour("cut \x1b[3") == "cut ");
}

TEST_CASE("the short name of a step") {
  CHECK(mud::short_step("[1/2] Building C object CMakeFiles/z.dir/adler32.c.o", "") ==
        "[1/2] Building C object adler32.c.o");
  // A source outside the folder CMake was given, as a native package's always is.
  CHECK(mud::short_step("Building CXX object CMakeFiles/bin_app.dir/work/app/src/a.cpp.o",
                        "/work/app") == "Building CXX object src/a.cpp.o");
  CHECK(mud::short_step(
            "Building CXX object CMakeFiles\\bin_app.dir\\C_\\work\\app\\src\\a.cpp.obj",
            "C:/work/app") == "Building CXX object src\\a.cpp.obj");
  CHECK(mud::short_step("Building CXX object lib/CMakeFiles/x.dir/a.cpp.o", "") ==
        "Building CXX object lib/a.cpp.o");
  CHECK(mud::short_step("Linking CXX executable app", "/work") == "Linking CXX executable app");
}
