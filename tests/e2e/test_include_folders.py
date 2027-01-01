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

    def warnings(self, res):
        return [line for line in res.err.splitlines() if line.startswith("warning: ") and " includes `<" in line]

    def test_a_project_that_has_its_own_headers_in_angle_brackets_builds_and_is_told(self):
        """As with mud 0.1.1, and the same on every system: src/ and tests/ for both forms."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"), "src/util/log.hpp": "#define LOG 1\n",
            "src/log.cpp": "#include <util/log.hpp>\nint log_level() { return LOG; }\n",
            "src/main.cpp": "#if !__has_include(<util/log.hpp>)\n#error was there with 0.1.1\n#endif\n"
                            "int log_level();\nint main() { return log_level() - 1; }\n",
            "tests/check.hpp": "#define CHECK(x) return !(x)\n",
            "tests/t.cpp": "#include <check.hpp>\nint log_level();\nint main() { CHECK(log_level() == 1); }\n"})
        told = ("warning: src/log.cpp:1 includes `<util/log.hpp>`, which is this project's own "
                '`src/util/log.hpp`: write `"util/log.hpp"`; the same in 2 more places')
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [told])
        # Once for each configure.
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [])
        res = self.mud("build", "--release", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [told])

        # Put right, it is built the new way; and back, without another word of the user's.
        for name in ("src/log.cpp", "src/main.cpp", "tests/t.cpp"):
            path = proj / name
            path.write_text(path.read_text(encoding="utf-8").replace("<util/log.hpp>", '"util/log.hpp"')
                            .replace("<check.hpp>", '"check.hpp"'), encoding="utf-8")
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [])
        (proj / "src/log.cpp").write_text("#include <util/log.hpp>\nint log_level() { return LOG; }\n",
                                          encoding="utf-8")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [told.split(";")[0]])

    def test_the_warning_names_a_header_that_hides_the_systems(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"), "src/util.hpp": "#define UTIL 1\n",
            "src/getopt.h": "#define OWN 1\n",
            "src/main.cpp": '#include <util.hpp>\n#include "getopt.h"\nint main() { return UTIL - OWN; }\n'})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [
            "warning: src/main.cpp:1 includes `<util.hpp>`, which is this project's own `src/util.hpp`: write "
            '`"util.hpp"`. Until then `<...>` looks in the project first, and `src/getopt.h` may be taken for '
            "the system's header of that name"])

    def test_a_header_that_is_called_as_the_systems_and_never_in_quotes(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"), "src/search.h": "inline int find_it() { return 0; }\n",
            "src/main.cpp": "#include <search.h>\nint main() { return find_it(); }\n"})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(len(self.warnings(res)), 1)
        self.assertIn("own `src/search.h` and not the system's", res.err)

    def test_a_folder_that_mud_toml_names_is_for_both_forms(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[[bin]]\nname = "app"\nmain = "src/main.cpp"\ninclude = ["src"]\n',
            "src/util/log.hpp": "#define LOG 1\n",
            "src/main.cpp": "#include <util/log.hpp>\nint main() { return LOG - 1; }\n"})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [])

    def test_a_member_and_a_library_of_another_project(self):
        files = {"include/lib.hpp": "int lib();\n", "src/own.hpp": "#define OWN 3\n",
                 "src/lib.cpp": "#include <own.hpp>\nint lib() { return OWN; }\n"}
        user = {"src/main.cpp": "#include <lib.hpp>\nint main() { return lib() - 3; }\n"}
        self.make_project("lib", {"mud.toml": PACKAGE.format("lib"), **files})
        proj = self.make_project("user", {
            "mud.toml": PACKAGE.format("user") + '\n[dependencies]\nlib = { path = "../lib" }\n', **user})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [])  # it is the library's author who can change it
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["lib", "user"]\n',
            "lib/mud.toml": PACKAGE.format("lib"), **{"lib/" + name: text for name, text in files.items()},
            "user/mud.toml": PACKAGE.format("user") + '\n[dependencies]\nlib = { path = "../lib" }\n',
            **{"user/" + name: text for name, text in user.items()}})
        res = self.mud("run", "-p", "user", cwd=root)
        self.assertOk(res)
        self.assertEqual(self.warnings(res), [
            "warning: lib/src/lib.cpp:1 includes `<own.hpp>`, which is this project's own `lib/src/own.hpp`: "
            'write `"own.hpp"`'])

    def test_headers_and_definitions_of_the_project_are_not_for_muds_own_source(self):
        """With Visual C++ a dev build has a source of mud's in each program, which includes <io.h> and
        <signal.h>."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[build]\ndefines = ["_CRT_ASSERT=broken"]\n',
            "src/io.h": "#define OWN_IO 1\n", "src/signal.h": "#define OWN_SIGNAL 2\n",
            "src/main.cpp": '#include "io.h"\n#include "signal.h"\nint main() { return OWN_IO + OWN_SIGNAL - 3; }\n',
            "tests/t.cpp": '#include "io.h"\nint main() { return OWN_IO - 1; }\n'})
        self.assertOk(self.mud("run", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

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


class OwnHeaders(MudTestCase):
    """A header that the project has, where no compiler looks: the help says what to write."""

    def test_where_the_header_is(self):
        manifest = PACKAGE.format("app")
        table = '\n[[{}]]\nname = "{}"\nmain = "{}"\ninclude = ["extern"]\n'
        cases = (
            ("src/a.cpp", "<odd.h>", "extern/odd.h", "`extern/odd.h` is in a folder where nothing looks for headers: in "
             'mud.toml, `private-include = ["extern"]` under [lib] names it for your library',
             '\n[lib]\nprivate-include = ["extern"]\n'),
            ("src/main.cpp", '"odd.h"', "extern/odd.h", '`include = ["extern"]` under the [[bin]] of `main = '
             '"src/main.cpp"` names it for that program', table.format("bin", "app", "src/main.cpp")),
            ("tests/t.cpp", '"odd.h"', "extern/odd.h", '`include = ["extern"]` under the [[test]] of `main = '
             '"tests/t.cpp"` names it for that test', table.format("test", "t", "tests/t.cpp")),
            ("src/main.cpp", '"odd.h"', "include/app/odd.h", "`include/app/odd.h` is included as `<app/odd.h>`", None),
            ("src/main.cpp", '"odd.h"', "src/net/odd.h", '`src/net/odd.h` is included as `"net/odd.h"`', None),
            ("src/main.cpp", '"odd.h"', "odd.h.in", "`odd.h.in` is filled in when it is in `src/`", None))
        for number, (source, written, header, told, rest) in enumerate(cases):
            with self.subTest(source=source, header=header):
                files = {"mud.toml": manifest, "src/main.cpp": "int main() {}\n", header: "#define ODD \"@PROJECT_NAME@\"\n"}
                files[source] = f"#include {written}\n" + ("int a;\n" if source == "src/a.cpp" else "int main() {}\n")
                proj = self.make_project(f"app{number}", files)
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 1)
                self.assertIn(told, res.err)
                if rest is not None:  # and it works
                    (proj / "mud.toml").write_text(manifest + rest, encoding="utf-8")
                    self.assertOk(self.mud("build", cwd=proj))

    @unittest.skipUnless(WINDOWS, "elsewhere <x.h> does not look in src/")
    def test_one_that_is_called_as_the_systems(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"), "src/signal.h": "void stop();\n",
            "src/main.cpp": '#include <signal.h>\nint main() { return SIGINT - 2; }\n'})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("this compiler may take `src/signal.h` for the system's header of that name", res.err)

    def test_one_of_another_member(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["libs/engine", "game"]\n',
            "libs/engine/mud.toml": PACKAGE.format("engine"), "libs/engine/include/engine/go.hpp": "int go();\n",
            "libs/engine/src/go.cpp": "int go() { return 0; }\n", "game/mud.toml": PACKAGE.format("game"),
            "game/src/main.cpp": "#include <engine/go.hpp>\nint main() { return go(); }\n"})
        res = self.mud("build", cwd=root)
        self.assertExit(res, 1)
        self.assertIn("`engine/go.hpp` belongs to the member `engine`: mud add engine -p game", res.err)
        self.assertOk(self.mud("add", "engine", "-p", "game", cwd=root))
        self.assertOk(self.mud("build", cwd=root))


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
