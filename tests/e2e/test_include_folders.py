"""What `#include` finds, include folders of one target, and files left out of a pattern
(docs/contracts/manifest.md, "Include directories" and "Layout conventions")."""

import sys
import unittest

from mudtest import MudTestCase

PACKAGE = '[package]\nname = "{}"\nversion = "0.1.0"\n'
WINDOWS = sys.platform == "win32"


class IncludeFolders(MudTestCase):
    def test_a_quoted_include_finds_src_from_everywhere(self):
        """Although the system of the two that have one has its own <getopt.h>."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"),
            "src/getopt.h": "#define OWN 1\n", "src/net/net.hpp": "#define NET 2\n",
            "src/net/http.cpp": '#include "net/net.hpp"\n#include "getopt.h"\n'
                                "int http() { return OWN + NET; }\n",
            "src/main.cpp": '#include "net/net.hpp"\nint http();\nint main() { return http() - NET - 1; }\n',
            "tests/support/check.hpp": "#define CHECK(x) if (!(x)) return 1\n",
            "tests/http.cpp": '#include "getopt.h"\n#include "support/check.hpp"\nint http();\n'
                              "int main() { CHECK(http() == OWN + 2); }\n",
            "src/c.c": '#include "getopt.h"\nint c_file(void) { return OWN; }\n'})
        self.assertOk(self.mud("run", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

    @unittest.skipIf(WINDOWS, "Visual C++ has one list of folders for both kinds of include")
    def test_an_angle_include_finds_the_systems(self):
        """<csignal> includes <signal.h>."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"),
            "src/signal.h": "#define OWN 1\n", "src/a.cpp": '#include "signal.h"\nint a() { return OWN; }\n',
            "src/main.cpp": "#include <csignal>\n#include <signal.h>\n#ifdef OWN\n#error the project's\n#endif\n"
                            "int a();\nint main() { std::signal(SIGINT, SIG_IGN); return a() - 1; }\n"})
        self.assertOk(self.mud("run", cwd=proj))

    @unittest.skipIf(WINDOWS, "Visual C++ has one list of folders for both kinds of include")
    def test_an_angle_include_of_a_header_in_src_is_explained(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"), "src/util/log.hpp": "#define LOG 1\n",
            "src/main.cpp": "#include <util/log.hpp>\nint main() { return LOG - 1; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn('write `#include "util/log.hpp"`', res.err.replace("\n        ", " "))
        manifest = proj / "mud.toml"
        manifest.write_text(PACKAGE.format("app") +
                            '\n[[bin]]\nname = "app"\nmain = "src/main.cpp"\ninclude = ["src"]\n',
                            encoding="utf-8")
        self.assertOk(self.mud("run", cwd=proj))

    def test_folders_of_one_target_reach_no_other(self):
        self.make_project("lib", {
            "mud.toml": PACKAGE.format("lib") + '\n[lib]\nprivate-include = ["third_party"]\n',
            "third_party/word.h": "#define WORD 4\n", "include/lib.h": "int lib();\n",
            "src/lib.cpp": "#include <word.h>\nint lib() { return WORD; }\n"})
        user = self.make_project("user", {
            "mud.toml": PACKAGE.format("user") + """
[[bin]]
name = "user"
main = "src/main.cpp"
include = ["extern"]

[[test]]
name = "t"
main = "tests/t.cpp"
include = ["tests/support"]

[dependencies]
lib = { path = "../lib" }
""",
            "extern/only_bin.h": "#define BIN 1\n", "tests/support/only_test.h": "#define TEST 1\n",
            "src/main.cpp": "#include <lib.h>\n#include <only_bin.h>\n#if __has_include(<only_test.h>) || "
                            "__has_include(<word.h>)\n#error another's\n#endif\n"
                            "int main() { return lib() - 3 - BIN; }\n",
            "tests/t.cpp": "#include <only_test.h>\n#if __has_include(<only_bin.h>)\n#error another's\n"
                           "#endif\nint main() { return TEST - 1; }\n"})
        self.assertOk(self.mud("run", cwd=user))
        self.assertOk(self.mud("test", cwd=user))
        res = self.mud("install", "--prefix", str(self.tmp / "out"), cwd=self.tmp / "lib")
        self.assertOk(res)
        self.assertFalse(list((self.tmp / "out").rglob("word.h")))


class Ports(MudTestCase):
    """The shape of real projects whose build.cmake had these lines
    (docs/notes/templates-tests-includes.md), now without one."""

    def test_ninja(self):
        """Six lines: files that src/*.cc takes too many of, and every include folder emptied, because
        src/getopt.h took the place of the system's."""
        proj = self.make_project("ninja", {
            "mud.toml": PACKAGE.format("ninja") + """
[lib]
sources = ["src/*.cc", "!src/*.in.cc", "!src/status_test.cc"]
include = []

[lib.windows]
sources = ["src/getopt.c"]

[[bin]]
name = "ninja"
main = "src/ninja.cc"

[[bin]]
main = "src/*_perftest.cc"

[[test]]
name = "ninja_test"
main = "src/ninja_test.cc"
sources = ["src/*_test.cc", "!src/status_test.cc"]
""",
            "src/getopt.h": "#ifndef _WIN32\n#error ninja's own, for Windows\n#endif\nint own_getopt();\n",
            "src/getopt.c": "int getopt_here;\n",
            "src/lexer.in.cc": "#error what re2c reads\n", "src/status_test.cc": "#error not built\n",
            "src/lexer.cc": "int lexer() { return 2; }\n",
            "src/build_test.cc": "int build_test() { return 0; }\n",
            "src/ninja_test.cc": "int build_test();\nint main() { return build_test(); }\n",
            "src/hash_perftest.cc": "int main() {}\n",
            "src/ninja.cc": "#ifdef _WIN32\n#include \"getopt.h\"\n#else\n#include <getopt.h>\n"
                            "#include <unistd.h>\n#endif\nint lexer();\nint main() { return lexer() - 2; }\n"})
        self.assertOk(self.mud("run", "--bin", "ninja", cwd=proj))
        self.assertOk(self.mud("run", "--bin", "hash_perftest", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

    def test_ftxui_and_yaml_cpp(self):
        """Tests, fuzzers and benchmarks beside the sources; the include folders of a test."""
        proj = self.make_project("ftxui", {
            "mud.toml": PACKAGE.format("ftxui") + """
[lib]
sources = ["!src/**/*_fuzzer.cpp", "!src/**/benchmark_test.cpp"]

[[test]]
name = "ftxui-tests"
main = "test/main.cpp"
sources = ["src/**/*_test.cpp", "!src/**/benchmark_test.cpp"]
include = ["test", "test/integration"]
""",
            "src/ftxui/dom/box.cpp": "int box() { return 1; }\n",
            "src/ftxui/dom/box_test.cpp": "int box();\nint box_test() { return box() - 1; }\n",
            "src/ftxui/dom/benchmark_test.cpp": "#error a benchmark\n",
            "src/ftxui/input_fuzzer.cpp": "#error a fuzzer\n",
            "test/mock.h": "int box_test();\n", "test/integration/gen.h": "#define GEN 0\n",
            "test/main.cpp": "#include <mock.h>\n#include <gen.h>\nint main() { return box_test() + GEN; }\n"})
        self.assertOk(self.mud("test", cwd=proj))
