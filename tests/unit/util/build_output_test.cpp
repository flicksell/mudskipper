#include "doctest/doctest.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>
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

TEST_CASE("Ninja's output: a run of CMake that failed has said why itself") {
  const std::string_view text =
      "[0/1] Re-running CMake...\n"
      "CMake Error at CMakeLists.txt:3 (message):\n  no\n"
      "FAILED: [code=1] build.ninja CMakeFiles/a.txt /work/app/cmake_install.cmake \n"
      "/usr/bin/cmake --regenerate-during-build -S/work/app -B/work/app/build\n"
      "ninja: error: rebuilding 'build.ninja': subcommand failed\n";
  const std::string expected = "BUILDING\n[0/1] Re-running CMake...\n"
                               "CMake Error at CMakeLists.txt:3 (message):\n  no\n";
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

TEST_CASE("Ninja's output: a file's name does nothing to the terminal, nor does what a step prints") {
  const std::string evil = "a\x1b[2K\x1b]0;title\x07.cpp.o";
  const std::string written = "a\\x1b[2K\\x1b]0;title\\x07.cpp.o";
  const std::string text = "[1/2] Building CXX object CMakeFiles/app.dir/" + evil +
                           "\n"
                           "FAILED: [code=1] CMakeFiles/app.dir/" + evil +
                           " \ncommand\n"
                           "\x1b[01;31m\x1b[Kerror:\x1b[m\x1b[K no\x1b[1A\x1b]0;title\x07 at all\x1b[31m\n"
                           "[2/2] Linking \x1b[32mapp\x1b[0m\n";
  const std::string expected = "BUILDING\n[1/2] Building CXX object " + written +
                               "\nFAILED: " + written +
                               "\n\x1b[01;31merror:\x1b[m no at all\x1b[31m\n\x1b[0m"
                               "[2/2] Linking app\n";
  CHECK(shown(text) == expected);
  CHECK(shown(text, 1) == expected);
  // With --verbose too, where it is not a terminal: there Ninja's lines are only passed on.
  mud::BuildOutputOptions everything;
  everything.everything = true;
  CHECK(shown("[1/1] " + evil + "\n", 1000, everything) == "BUILDING\n[1/1] a.cpp.o\n");
  // The command of a step that printed nothing is a tool's text as well.
  CHECK(shown("FAILED: x \nrun " + evil + "\n") == "BUILDING\nFAILED: x\nrun a.cpp.o\n");
}

TEST_CASE("the linker of Visual C++: its command is not shown, and a program that runs is named") {
  const std::string_view text =
      "FAILED: bin/app.exe \ncmd.exe /C \"cmake -E vs_link_exe\"\n"
      "LINK Pass 1: command \"C:\\VS\\link.exe /out:bin\\app.exe\" failed (exit code 1168) with the "
      "following output:\r\n"
      "LINK : fatal error LNK1168: cannot open bin\\app.exe for writing\r\n";
  CHECK(shown(text) == "BUILDING\nFAILED: bin/app.exe\n"
                       "LINK : fatal error LNK1168: cannot open bin\\app.exe for writing\n");
  const std::string help = "`bin\\app.exe` is in use: end it if it still runs, and build again";
  CHECK(mud::in_use_help(text) == help);
  CHECK(mud::in_use_help("LINK : fatal error LNK1104: cannot open file 'bin\\app.exe'\r\n") == help);
  CHECK(mud::in_use_help("ld.exe: cannot open output file bin\\app.exe: Permission denied\n") == help);
  CHECK(mud::in_use_help("LINK : fatal error LNK1104: cannot open file 'zlib.lib'\n").empty());
}

TEST_CASE("CMake's last lines are not shown when Ninja has it configure again, and all others are") {
  CHECK(shown("[0/2] Re-checking globbed directories...\n-- GLOB mismatch!\nThe following files were added:\n"
              "  +/p/shaders/ball.frag\n\n[1/2] Generating ball.frag.h\n")
            .find("ball.frag\n") == std::string::npos);
  CHECK(shown("[0/1] Re-running CMake...\n-- With tests\n-- Configuring done (0.0s)\nCMake Warning at CMakeLists.txt:3\n"
              "-- Generating done (0.0s)\n-- Build files have been written to: /a/b\n[1/1] Building CXX object a.o\n-- printed by a step\n") ==
        "BUILDING\n[0/1] Re-running CMake...\n-- With tests\nCMake Warning at CMakeLists.txt:3\n"
        "[1/1] Building CXX object a.o\n-- printed by a step\n");
}

TEST_CASE("a library of the store that the linker calls damaged is named with what to delete") {
  const std::filesystem::path store = std::filesystem::path("C:/home/mud") / "store";
  for (const char* output :
       {"CVTRES : fatal error CVT1107: 'C:\\home\\mud\\store\\fmt-01ab\\lib\\fmtd.lib' is corrupt\r\n",
        "x\nC:\\home\\mud\\store\\fmt-01ab\\lib\\fmtd.lib : fatal error LNK1136: invalid or corrupt file\r\n",
        "/usr/bin/ld: C:/home/mud/store/fmt-01ab/lib/libfmt.a: file format not recognized\n"}) {
    CAPTURE(output);
    CHECK(mud::damaged_library_help(output, store).find("delete " + (store / "fmt-01ab").string() + " and") !=
          std::string::npos);
  }
  CHECK(mud::damaged_library_help("'C:\\work\\own.lib' is corrupt\n", store).empty());
  CHECK(mud::damaged_library_help("C:/home/mud/store/fmt-01ab/include/fmt/base.h(3): error\n", store).empty());
}

TEST_CASE("a library or an object file that a scanner holds is told from one that is not there") {
  const std::string held = "LINK : fatal error LNK1104: cannot open file 'lib\\app.lib'\r\n";
  CHECK(mud::in_use_help("FAILED: [code=1104] lib/app.lib \r\n" + held)
            .starts_with("`lib\\app.lib` is open in another program, "));
  CHECK(mud::in_use_help("FAILED: [code=1104] bin/app.exe \r\n" + held).empty()); // only linked
  CHECK(mud::in_use_help("C:\\app\\a.cpp : fatal error C1083: Cannot open compiler generated file: "
                         "'C:\\app\\.mud\\a.cpp.obj': Permission denied\r\n")
            .starts_with("`a.cpp.obj` is open in another program, "));
}

TEST_CASE("the tests that Windows ended are told in words") {
  const std::vector<std::string> ended = mud::ended_tests(
      "<testsuite>\n\t<testcase name=\"fine\" status=\"run\">\n\t</testcase>\n"
      "\t<testcase name=\"wrong\" status=\"fail\">\n\t\t<failure message=\"Failed\"/>\n\t</testcase>\n"
      "\t<testcase name=\"bad\" status=\"fail\">\n\t\t<failure message=\"SEGFAULT\"/>\n\t</testcase>\n"
      "\t<testcase name=\"gone\" status=\"fail\">\n\t\t<failure message=\"Exit code 0xc0000409&#10;\"/>\n"
      "\t</testcase>\n</testsuite>\n");
  REQUIRE(ended.size() == 2);
  CHECK(ended[0] == "test `bad` was ended by an access violation or a stack overflow");
  CHECK(ended[1].starts_with("test `gone` was ended by abort(), "));
  CHECK(mud::ended_tests("").empty());
}

TEST_CASE("Ninja's output: why the build stopped is shown when nothing else says it") {
  CHECK(shown("[1/2] Building a\nninja: build stopped: Error writing to deps log: Permission denied.\n") ==
        "BUILDING\n[1/2] Building a\n"
        "ninja: build stopped: Error writing to deps log: Permission denied.\n");
  CHECK(shown("ninja: build stopped: interrupted by user.\n") == "");
}

TEST_CASE("text without its colours") {
  CHECK(mud::without_colour("\x1b[31mFAILED: \x1b[0ma.o \x1b[01;31m\x1b[Kerror\x1b[m") ==
        "FAILED: a.o error");
  CHECK(mud::without_colour("plain [1/2]") == "plain [1/2]");
  CHECK(mud::without_colour("cut \x1b[3") == "cut ");
  CHECK(mud::without_colour("\x1b[2Jsome name") == "\x1b[2Jsome name"); // no colour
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
  // CMake writes `_` for a space.
  CHECK(mud::short_step("CMakeFiles/bin_app.dir/C_/Users/Ada_L/my_app_(new)/src/a.cpp.obj",
                        "C:\\Users\\Ada L\\my app (new)") == "src/a.cpp.obj");
  // Quoted for a letter beyond ASCII.
  CHECK(mud::short_step("Building CXX object 'CMakeFiles/bin_a.dir/work/Käse/src/a.cpp.o'",
                        "/work/Käse") == "Building CXX object src/a.cpp.o");
  CHECK(mud::short_step("Building CXX object 'CMakeFiles/a.dir/Käse.cpp.o'", "") ==
        "Building CXX object Käse.cpp.o");
  // A member of a workspace, built in a folder of its own from sources elsewhere.
  CHECK(mud::short_step(
            "[2/9] Building CXX object member-app/CMakeFiles/bin_app.dir/work/ws/apps/app/a.cpp.o",
            "/work/ws") == "[2/9] Building CXX object apps/app/a.cpp.o");
  CHECK(mud::short_step("Building CXX object lib/CMakeFiles/x.dir/a.cpp.o", "") ==
        "Building CXX object lib/a.cpp.o");
  CHECK(mud::short_step("Linking CXX executable app", "/work") == "Linking CXX executable app");
}
