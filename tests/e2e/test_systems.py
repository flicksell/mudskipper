"""What is for one system only in mud.toml: tables for one system, the kinds of source that one has,
system libraries and flags (docs/contracts/manifest.md, "Tables for one system")."""

import os
import platform
import sys
import unittest

from mudtest import MudTestCase, REPO, remove_tree

HOST = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
OTHER = "windows" if HOST != "windows" else "linux"
FAMILY = "windows" if HOST == "windows" else "unix"
PACKAGE = '[package]\nname = "app"\nversion = "0.1.0"\n'
WRONG = "#error this file is for another system\n"


def say(name):
    """A source of a function `name` that returns its name."""
    return f'const char* {name}() {{ return "{name}"; }}\n'


def main_of(*names):
    declared = "".join(f"const char* {name}();\n" for name in names)
    calls = "".join(f"  std::puts({name}());\n" for name in names)
    return f"#include <cstdio>\n{declared}int main() {{\n{calls}}}\n"


class Tables(MudTestCase):
    def test_each_system_has_its_sources_definitions_and_libraries(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + """
[build]
links = ["Threads"]

[build.windows]
defines = ["SYSTEM=1"]

[build.macos]
defines = ["SYSTEM=2"]

[build.linux]
defines = ["SYSTEM=3"]

[lib]
sources = ["src/*.cpp"]

[lib.windows]
sources = ["src/*_win.cpp", "platform/extra.cpp"]
defines = ["PUBLIC_HERE"]
links = ["ws2_32"]

[lib.unix]
sources = ["src/*_posix.cpp"]
defines = ["PUBLIC_HERE"]
links = ["m"]

[[bin]]
name = "app"
main = "src/main.cpp"

[bin.unix]
defines = ["IN_PROGRAM"]

[bin.windows]
defines = ["IN_PROGRAM"]
links = ["user32"]
""",
            "src/net_win.cpp": "#ifndef _WIN32\n" + WRONG + "#endif\n#include <winsock2.h>\n"
                               "int net() { WSADATA data; return WSAStartup(0x202, &data); }\n",
            "platform/extra.cpp": "#ifndef _WIN32\n" + WRONG + "#endif\n",
            "src/net_posix.cpp": "#ifdef _WIN32\n" + WRONG + "#endif\nint net() { return 0; }\n",
            "src/main.cpp": """#include <cstdio>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif
#ifndef PUBLIC_HERE
#error the definition of the library is missing
#endif
#ifndef IN_PROGRAM
#error the definition of the program is missing
#endif
int net();
int main() {
  int net_result = 1;
  std::thread([&] { net_result = net(); }).join();
#ifdef _WIN32
  if (GetSystemMetrics(SM_CXSCREEN) < 0) return 1;
#endif
  std::printf("%d %d\\n", SYSTEM, net_result);
}
""",
        })
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        number = {"windows": 1, "macos": 2, "linux": 3}[HOST]
        self.assertEqual(res.out, f"{number} 0\n")

    def test_a_table_for_another_system_changes_nothing_but_is_checked(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + f'\n[lib.{OTHER}]\nsources = ["src/other.cpp"]\nlinks = ["nowhere"]\n',
            "src/other.cpp": WRONG, "src/here.cpp": say("here"), "src/main.cpp": main_of("here")})
        self.assertEqual(self.mud("run", cwd=proj).out, "here\n")
        (proj / "src/other.cpp").rename(proj / "src/another.cpp")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn(f"`sources` of [lib.{OTHER}] matches no source file: `src/other.cpp`", res.err)

    def test_a_file_or_a_table_of_another_system_is_explained(self):
        header, table = ("windows.h", "lib.windows") if HOST != "windows" else ("unistd.h", "lib.unix")
        proj = self.make_project("app", {"mud.toml": PACKAGE, "src/main.cpp": "int main() {}\n",
                                         "src/other.cpp": f"#include <{header}>\n"})
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        said = self.assertErrorFormat(failed, require_help=True)[1]
        self.assertIn(f"`{header}` is a header of ", said)
        self.assertIn(f"under [{table}]", said)
        (proj / "mud.toml").write_text(PACKAGE + '\n[lib.posix]\nsources = ["src/other.cpp"]\n', encoding="utf-8")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 2)
        self.assertIn("is called `windows`, `macos`, `linux` or `unix`", failed.err)

    def test_links_need_no_library_and_reach_the_users_of_one(self):
        """A program alone, with no [lib] and no [[bin]]; and a library used from another project."""
        framework = '[build.macos]\nlinks = ["-framework CoreFoundation"]\n'
        use = ("#ifdef __APPLE__\n#include <CoreFoundation/CoreFoundation.h>\n"
               "int length() { return (int)CFStringGetLength(CFSTR(\"abc\")); }\n"
               "#elif defined(_WIN32)\n#include <winsock2.h>\n"
               "int length() { WSADATA data; return WSAStartup(0x202, &data) + 3; }\n"
               "#else\nint length() { return 3; }\n#endif\n")
        links = f'\n{framework}\n[build.windows]\nlinks = ["ws2_32"]\n'
        alone = self.make_project("app", {
            "mud.toml": PACKAGE + links, "src/main.cpp": use + "int main() { return length() - 3; }\n"})
        self.assertOk(self.mud("run", cwd=alone))

        self.make_project("measure", {
            "mud.toml": PACKAGE.replace("app", "measure") + '\n[lib]\nlinks = ["Threads"]\n' + links,
            "include/measure.hpp": "int length();\n", "src/measure.cpp": use})
        user = self.make_project("user", {
            "mud.toml": PACKAGE.replace("app", "user") +
            '\n[dependencies]\nmeasure = { path = "../measure" }\n',
            "src/main.cpp": "#include <measure.hpp>\nint main() { return length() - 3; }\n"})
        self.assertOk(self.mud("run", cwd=user))
        # Each has a row, those of the other systems' tables none.
        status = self.mud("status", cwd=self.tmp / "measure")
        self.assertOk(status)
        here = {"macos": ["CoreFoundation"], "windows": ["ws2_32"], "linux": []}[HOST]
        self.assertEqual([line.split() for line in status.out.splitlines()[1:]],
                         [[name, "the", "platform"] for name in [*here, "Threads"]], msg=repr(status))

    def test_a_workspace(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n',
            "one/mud.toml": PACKAGE.replace("app", "one") +
            '\n[lib]\nlinks = ["Threads"]\n[lib.windows]\nsources = ["src/win.cpp"]\n'
            '[lib.unix]\nsources = ["src/posix.cpp"]\n',
            "one/include/one.hpp": "const char* one();\n",
            "one/src/win.cpp": "#ifndef _WIN32\n" + WRONG + "#endif\n" + say("one"),
            "one/src/posix.cpp": "#ifdef _WIN32\n" + WRONG + "#endif\n" + say("one"),
            "two/mud.toml": PACKAGE.replace("app", "two") +
            '\n[dependencies]\none = { path = "../one" }\n',
            "two/src/main.cpp": main_of("one")})
        self.assertEqual(self.mud("run", "-p", "two", cwd=root).out, "one\n")


class Kinds(MudTestCase):
    def test_files_of_other_systems_are_passed_over(self):
        others = {
            "windows": {"src/a.m": "@@", "src/b.mm": "@@", "src/c.S": "@@", "tests/gui.mm": "@@"},
            "macos": {"src/d.asm": "@@", "src/e.rc": "@@", "src/f.manifest": "@@"},
            "linux": {"src/a.m": "@@", "src/b.mm": "@@", "src/d.asm": "@@", "src/e.rc": "@@",
                      "src/f.manifest": "@@", "tests/gui.mm": "@@"},
        }[HOST]
        proj = self.make_project("app", {
            "mud.toml": PACKAGE, "src/main.cpp": main_of("here"), "src/here.cpp": say("here"),
            "tests/t.cpp": "int main() {}\n", **others})
        self.assertOk(self.mud("test", cwd=proj))
        self.assertEqual(self.mud("run", cwd=proj).out, "here\n")

    @unittest.skipIf(HOST == "windows", "the assembler of GCC and Clang")
    def test_assembly(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE,
            "src/main.cpp": 'extern "C" int three();\nint main() { return three() - 3; }\n',
            "src/three.S": """#ifdef __APPLE__
#define NAME _three
#else
#define NAME three
#endif
.text
.globl NAME
NAME:
#ifdef __aarch64__
  mov w0, #3
#else
  movl $3, %eax
#endif
  ret
#ifdef __ELF__
.section .note.GNU-stack,"",%progbits
#endif
"""})
        self.assertOk(self.mud("run", cwd=proj))

    @unittest.skipUnless(HOST == "windows", "Microsoft's assembler")
    def test_assembly_of_microsoft(self):
        text = {
            "ARM64": "  EXPORT three\n  AREA |.text|, CODE, READONLY\nthree PROC\n  mov w0, #3\n"
                     "  ret\n  ENDP\n  END\n",
        }.get(platform.machine(), ".code\nthree proc\n  mov eax, 3\n  ret\nthree endp\nend\n")
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + '\n[build]\nwarnings = "all"\nwarnings-as-errors = true\n'
                                  'flags = ["/bigobj"]\n',
            "src/main.cpp": 'extern "C" int three();\nint main() { return three() - 3; }\n',
            "src/three.asm": text})
        self.assertOk(self.mud("run", cwd=proj))

    @unittest.skipUnless(HOST == "windows", "resources are for Windows")
    def test_resources_and_a_manifest_are_the_programs(self):
        """Though src/ is the library's: the linker takes no resource out of a static library."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + '\n[build]\nflags = ["/bigobj"]\nlinks = ["user32"]\n',
            "src/app.rc": '#include "ids.h"\nSTRINGTABLE\nBEGIN\n  IDS_HELLO "from a resource"\nEND\n',
            "src/ids.h": "#define IDS_HELLO 101\n",
            "src/utf8.manifest": '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
            '<assembly manifestVersion="1.0" xmlns="urn:schemas-microsoft-com:asm.v1">\n'
            "  <application><windowsSettings>\n"
            '    <activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">'
            "UTF-8</activeCodePage>\n  </windowsSettings></application>\n</assembly>\n",
            "src/other.cpp": say("other"),
            "src/main.cpp": """#include <windows.h>
#include <cstdio>
#include "ids.h"
const char* other();
int main() {
  char text[100] = "";
  LoadStringA(GetModuleHandleA(nullptr), IDS_HELLO, text, sizeof text);
  std::printf("%s, %u, %s\\n", text, GetACP(), other());
}
"""})
        for flags in ((), ("--release",)):
            res = self.mud("run", *flags, cwd=proj)
            self.assertOk(res)
            self.assertEqual(res.out, "from a resource, 65001, other\n")

    @unittest.skipUnless(HOST == "windows" and os.environ.get("CXX", "cl") == "cl", "modules with Visual C++")
    def test_a_module_as_the_documents_add_it(self):
        text = (REPO / "docs" / "build-cmake.md").read_text(encoding="utf-8")
        script = text.split("## Use a C++20 module", 1)[1].split("```cmake\n", 1)[1].split("```", 1)[0]
        proj = self.make_project("tool", {
            "mud.toml": PACKAGE.replace("app", "tool"), "build.cmake": script,
            "src/shapes.cppm": "export module shapes;\nexport int sides() { return 3; }\n",
            "src/main.cpp": "import shapes;\nint main() { return sides() - 3; }\n"})
        self.assertOk(self.mud("run", cwd=proj))

    @unittest.skipIf(HOST == "macos", "Objective-C is compiled there")
    def test_objective_c_is_not_compiled_elsewhere(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE, "src/main.cpp": 'extern "C" int twice(int);\nint main() { return twice(0); }\n',
            "src/twice.m": "int twice(int n) { return n * 2; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertFailed(res)
        self.assertIn("help: `src/twice.m` is not compiled, because Objective-C is for macOS only", res.err)

    @unittest.skipUnless(HOST == "macos", "Objective-C is for macOS")
    def test_objective_c(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + '\n[build]\nwarnings = "all"\n',
            "src/main.cpp": 'int length();\nextern "C" int twice(int);\n'
                            "int main() { return length() == 4 && twice(2) == 4 ? 0 : 1; }\n",
            "src/twice.m": "#import <Foundation/Foundation.h>\n"
                           "int twice(int n) { return [[NSNumber numberWithInt:n] intValue] * 2; }\n",
            "src/length.mm": "#import <Foundation/Foundation.h>\n"
                             'int length();\nint length() { return (int)[[NSString stringWithUTF8String:"four"] length]; }\n'})
        res = self.mud("build", cwd=proj)
        self.assertFailed(res)
        self.assertIn("help: the Objective-C classes are those of a framework that is not linked: "
                      'name it in mud.toml, as in `links = ["-framework Cocoa"]` under [build.macos]',
                      res.err)
        with open(proj / "mud.toml", "a", encoding="utf-8") as manifest:
            manifest.write('\n[build.macos]\nlinks = ["-framework Foundation"]\n')
        self.assertOk(self.mud("run", cwd=proj))


    @unittest.skipUnless(HOST == "macos", "Objective-C is for macOS")
    def test_programs_and_tests_that_are_objective_c(self):
        """Each links the library whole, for which CMake has nothing in these languages."""
        use = ("#import <Foundation/Foundation.h>\n{}int here();\n"
               "int main() {{ return here() == (int)[@\"four\" length] ? 0 : 1; }}\n")
        for name, main, library in (("cxx", "mm", "cpp"), ("c", "m", "c"), ("c-main", "c", "m")):
            with self.subTest(name):
                body = use.format("") if main != "c" else "int here(void);\nint main(void) { return here() - 4; }\n"
                proj = self.make_project(name, {
                    "mud.toml": PACKAGE + '\n[build.macos]\nlinks = ["-framework Foundation"]\n',
                    f"src/main.{main}": body, f"tests/gui.{main}": body,
                    f"src/here.{library}": "int here() { return 4; }\n"})
                self.assertOk(self.mud("run", cwd=proj))
                self.assertOk(self.mud("test", cwd=proj))

    @unittest.skipUnless(HOST == "macos", "Objective-C is for macOS")
    def test_a_program_that_build_cmake_makes_of_an_objective_c_file(self):
        """src/main.mm and tests/gui.mm were in no target of 0.1.1's, and are the script's alone."""
        code = "#import <Cocoa/Cocoa.h>\nint main() { return NSApp == nil ? 0 : 1; }\n"
        proj = self.make_project("app", {
            "mud.toml": PACKAGE, "src/here.cpp": say("here"), "src/main.mm": code, "tests/gui.mm": code,
            "tests/plain.cpp": "int main() {}\n",
            "build.cmake": "enable_language(OBJCXX)\n"
                           'add_executable(viewer "${MUD_PROJECT_DIR}/src/main.mm")\n'
                           'add_executable(shown "${MUD_PROJECT_DIR}/tests/gui.mm")\n'
                           'target_link_libraries(viewer PRIVATE "-framework Cocoa")\n'
                           'target_link_libraries(shown PRIVATE "-framework Cocoa")\n'
                           "add_test(NAME shown COMMAND shown)\n"})
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("build.cmake adds `src/main.mm`, `tests/gui.mm`, which mud compiles without it", res.err)
        self.assertTrue((proj / ".mud/build/dev/bin/viewer").exists())
        with open(proj / "build.cmake", "a", encoding="utf-8") as script:
            script.write("install(TARGETS viewer RUNTIME DESTINATION bin)\n")
        self.assertOk(self.mud("install", "--prefix", self.tmp / "out", cwd=proj))
        self.assertEqual([file.name for file in (self.tmp / "out/bin").iterdir()], ["viewer"])

    @unittest.skipUnless(HOST == "macos", "Objective-C is for macOS")
    def test_a_project_of_0_1_1_that_adds_its_objective_c_itself(self):
        """As the documents of 0.1.1 said to: the framework is the program's, and the test, which
        links the whole library, has neither."""
        script = ("enable_language(OBJCXX)\n"
                  'target_sources(bin_viewer PRIVATE "${MUD_PROJECT_DIR}/src/window.mm")\n'
                  'target_link_libraries(bin_viewer PRIVATE "-framework Cocoa")\n')
        files = {
            "mud.toml": PACKAGE.replace("app", "viewer"), "build.cmake": script,
            "src/main.cpp": "int window();\nint main() { return window(); }\n",
            "src/window.mm": "#import <Cocoa/Cocoa.h>\nint window() { return NSApp == nil ? 0 : 1; }\n",
            "tests/plain.cpp": "int main() {}\n"}
        for more in ({}, {"src/other.cpp": say("other")}):  # with and without another file of the library
            with self.subTest(more=bool(more)):
                proj = self.make_project("viewer" + "-more" * bool(more), {**files, **more})
                self.twice(proj, "src/window.mm", "run")
                self.assertOk(self.mud("test", cwd=proj))
                # And once the line is gone, with the framework in mud.toml.
                (proj / "build.cmake").unlink()
                with open(proj / "mud.toml", "a", encoding="utf-8") as manifest:
                    manifest.write('\n[build.macos]\nlinks = ["-framework Cocoa"]\n')
                res = self.mud("run", cwd=proj)
                self.assertOk(res)
                self.assertNotIn("warning", res.err)

    def twice(self, proj, file, command, out=None):
        res = self.mud(command, cwd=proj)
        self.assertOk(res)
        if out is not None:
            self.assertEqual(res.out, out)
        said = (f"warning: build.cmake adds `{file}`, which mud compiles without it: remove that from "
                "build.cmake\n")
        self.assertEqual(res.err.count("warning"), 1, msg=repr(res))
        self.assertIn(said, res.err)
        again = self.mud("build", cwd=proj)  # said once for each configure
        self.assertOk(again)
        self.assertNotIn("warning", again.err)

    def test_a_file_that_build_cmake_adds_too_is_compiled_once(self):
        kind = {"windows": "app.rc", "macos": "kind.m", "linux": "kind.S"}[HOST]
        text = {"windows": '1 VERSIONINFO\nFILEVERSION 1,0,0,0\nBEGIN\nEND\n', "macos": "int kind;\n",
                "linux": ".globl kind\nkind:\n.section .note.GNU-stack,\"\",%progbits\n"}[HOST]
        language = {"windows": "RC", "macos": "OBJC", "linux": "ASM"}[HOST]
        files = {"mud.toml": PACKAGE, "src/main.cpp": main_of("here"), "src/here.cpp": say("here"),
                 "src/" + kind: text}
        for name, script, file in (
                ("the-program", "target_sources(bin_app PRIVATE \"${MUD_PROJECT_DIR}/src/%s\")\n" % kind, kind),
                ("the-library", "target_sources(app PRIVATE \"${MUD_PROJECT_DIR}/src/here.cpp\")\n", "here.cpp"),
                ("its-own", "add_library(own OBJECT \"${MUD_PROJECT_DIR}/src/%s\")\n"
                            "target_sources(bin_app PRIVATE $<TARGET_OBJECTS:own>)\n" % kind, kind)):
            with self.subTest(name):
                proj = self.make_project(name, {**files, "build.cmake": f"enable_language({language})\n{script}"})
                self.twice(proj, "src/" + file, "run", "here\n")

    def test_a_member_and_an_edit_of_build_cmake_are_told_too(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["one"]\n', "one/mud.toml": PACKAGE.replace("app", "one"),
            "one/src/here.cpp": say("here"), "one/src/main.cpp": main_of("here"),
            "one/build.cmake": "# nothing yet\n"})
        self.assertNotIn("warning", self.mud("build", cwd=root).err)
        (root / "one/build.cmake").write_text(
            'target_sources(one PRIVATE "${MUD_PROJECT_DIR}/src/here.cpp")\n', encoding="utf-8")
        res = self.mud("build", cwd=root)
        self.assertOk(res)
        self.assertIn("warning: one: build.cmake adds `src/here.cpp`, which mud compiles without it",
                      res.err, msg=repr(res))


class Flags(MudTestCase):
    def test_flags_reach_the_projects_own_code_and_no_library(self):
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "rev": rev}})
        files = {
            "mud.toml": PACKAGE + '\n[dependencies]\nbasic-leaf = "1"\n',
            "src/main.cpp": "#include <basic_leaf.hpp>\n#include <cstdio>\n"
                            "#ifndef WHO\n#define WHO \"nobody\"\n#endif\n"
                            'int main() { std::printf("%s %d\\n", WHO, basic_leaf_value() != 0); }\n'}
        proj = self.make_project("app", files)
        self.assertEqual(self.mud("run", cwd=proj).out, "nobody 1\n")
        define = "/DWHO=" if HOST == "windows" else "-DWHO="
        (proj / "mud.toml").write_text(
            files["mud.toml"] + f"\n[build.{FAMILY}]\nflags = ['{define}\"flags; a > b\"']\n"
            f"\n[build.{OTHER}]\nflags = ['--no-such-flag']\n", encoding="utf-8")
        self.assertEqual(self.mud("run", cwd=proj).out, "flags; a > b 1\n")
        self.assertEqual(len(self.entries("basic-leaf")), 1)

    def test_a_flag_can_take_back_a_warning(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE + '\n[build]\nwarnings-as-errors = true\n'
            '[build.windows]\nflags = ["/wd4101"]\n'
            '[build.unix]\nflags = ["-Wno-unused-variable"]\n',
            "src/main.cpp": "int main() { int unused; }\n"})
        self.assertOk(self.mud("build", cwd=proj))

    @unittest.skipUnless(HOST == "windows", "what Visual C++ is told")
    def test_visual_cpp_does_as_other_compilers(self):
        """UTF-8 sources, a true __cplusplus, and no warning for what the C standard has, however
        the project asks for that itself."""
        strict = PACKAGE + '\n[build]\nwarnings-as-errors = true\n'
        main = ("#include <cstdio>\n#include <cstring>\n"
                "static_assert(__cplusplus >= 202002L);\n"
                "static_assert(sizeof(\"\u00e9\u20ac\") == 6);\n"
                "int main() { char copy[4]; std::strcpy(copy, \"abc\"); std::puts(copy); }\n")
        own = "#define _CRT_SECURE_NO_WARNINGS\n"
        define = '"_CRT_SECURE_NO_WARNINGS"'
        script = "target_compile_definitions(bin_app PRIVATE _CRT_SECURE_NO_WARNINGS)\n"
        for name, manifest, source, more in (
                ("plain", strict, main, {}),
                ("in the source", strict, own + main, {}),
                ("in mud.toml", strict + f"defines = [{define}]\n", main, {}),
                ("in build.cmake", strict, main, {"build.cmake": script})):
            with self.subTest(name):
                proj = self.make_project(name.replace(" ", "-"), {
                    "mud.toml": manifest, "src/main.cpp": source, **more})
                res = self.mud("run", cwd=proj)
                self.assertOk(res)
                self.assertEqual(res.out, "abc\n")
                self.assertNotIn("warning", res.err)
        # And as before for a project that asks for it.
        proj = self.make_project("as-before", {
            "mud.toml": PACKAGE + '\n[build.windows]\nflags = ["/source-charset:.1252", '
            '"/execution-charset:.1252", "/Zc:__cplusplus-", "/U_CRT_SECURE_NO_WARNINGS"]\n',
            "src/main.cpp": "#include <cstdio>\n#include <cstring>\n"
                            "int main() { char copy[4]; std::strcpy(copy, \"abc\");\n"
                            '  std::printf("%ld %d\\n", __cplusplus, (int)sizeof("\u00e9")); }\n'})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("C4996", res.err)
        if "clang" not in os.environ.get("CXX", ""):
            self.assertEqual(res.out, "199711 3\n")


class Dependencies(MudTestCase):
    """`systems` of a dependency: as `profiles`, in test_deps_profiles.py."""

    GUARDED = ("#include <cstdio>\n#if __has_include(<basic_leaf.hpp>)\n#include <basic_leaf.hpp>\n"
               'int main() { std::printf("leaf %d\\n", basic_leaf_value() != 0); }\n#else\n'
               'int main() { std::puts("no leaf"); }\n#endif\n')
    UNGUARDED = "#include <basic_leaf.hpp>\nint main() { return basic_leaf_value() == 0; }\n"

    def setUp(self):
        super().setUp()
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "rev": rev}})

    def leaf(self, systems, main=GUARDED, **files):
        return self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\n'
                        f'basic-leaf = {{ version = "1", systems = ["{systems}"] }}\n',
            "src/main.cpp": main, **files})

    def test_another_systems_is_left_out_and_pinned(self):
        proj = self.leaf(OTHER, **{"build.cmake": "if(TARGET basic-leaf::basic-leaf)\n"
                                                  '  message(FATAL_ERROR "there")\nendif()\n'})
        self.assertRegex(self.mud("status", cwd=proj).out,
                         rf"basic-leaf +mud store, {OTHER} only, not built\n")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "no leaf\n")
        self.assertIn(f"Skipping `basic-leaf`, which mud.toml has on {OTHER} only\n", res.err)
        self.assertEqual(self.entries("basic-leaf"), [])
        self.assertEqual(list((self.home / "src").glob("basic-leaf*")), [])
        self.assertIn('name = "basic-leaf"', (proj / "mud.lock").read_text(encoding="utf-8"))
        self.assertRegex(self.mud("status", cwd=proj).out,
                         rf"basic-leaf +mud store 1.0.0, {OTHER} only, not built\n")
        tree = self.mud("tree", cwd=proj)
        self.assertEqual(tree.out, f"app v0.1.0\n  basic-leaf 1.0.0 ({OTHER} only)\n")
        self.assertEqual(tree.err, "", msg=repr(tree))
        self.assertIn(f"[dependencies] of mud.toml, on {OTHER} only\n",
                      self.mud("info", "basic-leaf", cwd=proj).out)

    def test_the_lockfile_is_the_same_on_every_system(self):
        locks = []
        for systems in (OTHER, HOST, FAMILY):
            proj = self.leaf(systems)
            res = self.mud("run", cwd=proj)
            self.assertOk(res)
            self.assertEqual(res.out, "no leaf\n" if systems == OTHER else "leaf 1\n")
            locks.append((proj / "mud.lock").read_text(encoding="utf-8"))
            remove_tree(proj)
        self.assertEqual(locks[0], locks[1])
        self.assertEqual(locks[0], locks[2])

    def test_a_library_that_mud_does_not_build(self):
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\n'
                        f'vendor = {{ from-machine = true, libs = ["nowhere"], systems = ["{OTHER}"] }}\n',
            "src/main.cpp": "int main() {}\n"})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn(f"Skipping `vendor`, which mud.toml has on {OTHER} only\n", res.err)
        self.assertRegex(self.mud("status", cwd=proj).out,
                         rf"vendor +not used here: mud.toml has it on {OTHER} only\n")
        self.assertEqual(self.mud("tree", cwd=proj).out, f"app v0.1.0\n  vendor ({OTHER} only)\n")

    def test_a_forgotten_guard_is_explained(self):
        proj = self.leaf(OTHER, self.UNGUARDED)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn(f"`basic_leaf.hpp` belongs to `basic-leaf`, which mud.toml has on {OTHER} only: "
                      "put the code that needs it inside `#if __has_include(<basic_leaf.hpp>)`, or "
                      "remove `systems` from its entry", res.err, msg=repr(res))

    def test_a_cmake_project_does_not_find_it(self):
        url, rev = self.lib_repo("alpha")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})
        for fixture in ("wrapped/optional-find", "wrapped/find-package"):
            proj = self.project(fixture)
            (proj / "mud.toml").write_text(
                f'[package]\nname = "{proj.name}"\nversion = "0.1.0"\n\n[cmake]\n'
                'root = "CMakeLists.txt"\n\n[dependencies]\n'
                f'alpha = {{ version = "1", systems = ["{OTHER}"] }}\n', encoding="utf-8")
            res = self.mud("run", cwd=proj)
            if fixture.endswith("optional-find"):
                self.assertEqual(res.out, "without alpha\n", msg=repr(res))
            else:
                self.assertExit(res, 1)
                self.assertIn("requires the CMake package `alpha`, and mud.toml has `alpha` on "
                              f"{OTHER} only", res.err, msg=repr(res))
                self.assertIn("remove `systems` from the entry of `alpha`", res.err)

    def test_add(self):
        proj = self.make_project("app", {"mud.toml": PACKAGE, "src/main.cpp": self.GUARDED})
        res = self.mud("add", "basic-leaf", "--system", "macos", "--system", "linux", "--profile",
                       "dev", cwd=proj)
        self.assertOk(res)
        self.assertIn("Adding basic-leaf 1.0.0 to dependencies, on macos and linux and in the dev "
                      "profile only", res.err)
        self.assertIn('basic-leaf = { version = "1.0.0", profiles = ["dev"], systems = ["macos", '
                      '"linux"] }\n', (proj / "mud.toml").read_text(encoding="utf-8"))
        res = self.mud("add", "basic-leaf", "--system", "beos", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("the systems are: windows, macos, linux, unix", res.err)


class Ports(MudTestCase):
    """The shape of real projects whose build.cmake had these lines (docs/notes/one-system.md), a few
    files of each, now without a build.cmake."""

    def project_of(self, manifest, files):
        name = manifest.split('"')[1]
        return self.make_project(name, {"mud.toml": manifest, **files})

    def on(self, system, text):
        guard = "#ifndef _WIN32\n" if system == "windows" else "#ifdef _WIN32\n"
        return guard + WRONG + "#endif\n" + text

    def test_ninja(self):
        proj = self.project_of("""[package]
name = "ninja"
version = "1.14.0"
cpp = 17

[build]
msvc-runtime = "static"

[build.windows]
defines = ["_CRT_NONSTDC_NO_DEPRECATE", "NOMINMAX"]
flags = ["/wd4100", "/wd4706", "/wd4702", "/GR-"]

[lib]
sources = ["src/*.cc"]
include = []

[lib.windows]
sources = ["src/*-win32.cc", "src/getopt.c"]

[lib.unix]
sources = ["src/*-posix.cc", "src/browse.cc"]

[[bin]]
name = "ninja"
main = "src/ninja.cc"

[bin.windows]
sources = ["windows/ninja.manifest"]

[bin.unix]
defines = ["NINJA_HAVE_BROWSE"]

[[test]]
name = "ninja_test"
main = "src/ninja_test.cc"
sources = ["src/*_test.cc"]

[test.windows]
sources = ["src/includes_normalize_test.cc", "windows/ninja.manifest"]
""", {
            "src/build.cc": say("build"),
            "src/subprocess-win32.cc": self.on("windows", say("subprocess")),
            "src/subprocess-posix.cc": self.on("unix", say("subprocess")),
            "src/browse.cc": self.on("unix", say("browse")),
            "src/getopt.c": self.on("windows", "int getopt_here;\n"),
            "src/ninja.cc": main_of("build", "subprocess").replace(
                "int main", "#if defined(NINJA_HAVE_BROWSE) == defined(_WIN32)\n#error browse\n#endif\n"
                            "int main"),
            "src/build_test.cc": say("build_test"),
            "src/includes_normalize_test.cc": self.on("windows", say("normalize_test")),
            "src/ninja_test.cc": main_of("build", "build_test"),
            "windows/ninja.manifest":
                '<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">\n'
                "</assembly>\n",
        })
        self.assertEqual(self.mud("run", cwd=proj).out, "build\nsubprocess\n")
        self.assertOk(self.mud("test", cwd=proj))

    def test_uncrustify(self):
        proj = self.project_of("""[package]
name = "uncrustify"
version = "0.84.0"
cpp = 17

[build.windows]
defines = ["_CRT_NONSTDC_NO_WARNINGS"]

[[bin]]
name = "uncrustify"
main = "src/uncrustify.cpp"
sources = ["src/**/*.cpp"]

[bin.windows]
sources = ["src/uncrustify.rc"]
""", {"src/uncrustify.cpp": main_of("align"), "src/align/align.cpp": say("align"),
              "src/uncrustify.rc": "1 VERSIONINFO\nFILEVERSION 0,84,0,0\nBEGIN\nEND\n"})
        self.assertEqual(self.mud("run", cwd=proj).out, "align\n")

    def test_ccache(self):
        proj = self.project_of("""[package]
name = "ccache"
version = "4.14.0"

[build.windows]
defines = ["WIN32_LEAN_AND_MEAN", "_CRT_NONSTDC_NO_WARNINGS"]
flags = ["/Zc:preprocessor"]

[lib]
sources = ["src/ccache/**/*.cpp"]
include = ["src"]

[lib.windows]
sources = ["src/ccache/util/winnamedpipeclient.cpp", "src/win32-compat/*.c"]
defines = ["STATIC_GETOPT"]
links = ["psapi", "ws2_32"]

[lib.unix]
sources = ["src/ccache/signalhandler.cpp"]

[[bin]]
name = "ccache"
main = "src/ccache/main.cpp"

[[test]]
name = "unittest"
main = "unittest/main.cpp"
sources = ["unittest/*.cpp"]

[test.windows]
sources = ["unittest/test_bsdmkstemp.cpp"]

[test.unix]
sources = ["unittest/test_storage_remote_helper.cpp"]
""", {
            "src/ccache/hash.cpp": say("hash"),
            "src/ccache/signalhandler.cpp": self.on("unix", say("client")),
            "src/ccache/util/winnamedpipeclient.cpp": self.on(
                "windows", "#include <winsock2.h>\n#include <psapi.h>\nconst char* client() {\n"
                           "  WSADATA data;\n  PROCESS_MEMORY_COUNTERS used;\n"
                           "  return WSAStartup(0x202, &data) == 0 &&\n"
                           "    GetProcessMemoryInfo(GetCurrentProcess(), &used, sizeof used)\n"
                           '    ? "client" : "none";\n}\n'),
            "src/win32-compat/getopt.c": self.on("windows", "int getopt_here;\n"),
            "src/ccache/main.cpp": main_of("hash", "client"),
            "unittest/main.cpp": main_of("hash"),
            "unittest/test_bsdmkstemp.cpp": self.on("windows", say("bsd")),
            "unittest/test_storage_remote_helper.cpp": self.on("unix", say("remote")),
        })
        self.assertEqual(self.mud("run", cwd=proj).out, "hash\nclient\n")
        self.assertOk(self.mud("test", cwd=proj))

    def test_jolt_and_llama(self):
        """Their flags, definitions and libraries by system."""
        proj = self.project_of("""[package]
name = "jolt"
version = "5.7.0"
cpp = 17

[build.windows]
flags = ["/GR-", "/fp:fast", "/Zc:inline", "/bigobj"]

[build.unix]
flags = ["-fno-rtti", "-fno-exceptions"]

[build.macos]
defines = ["_DARWIN_C_SOURCE"]

[build.linux]
defines = ["_GNU_SOURCE"]

[lib]
links = ["Threads"]

[lib.windows]
defines = ["JPH_FLOATING_POINT_EXCEPTIONS_ENABLED"]
links = ["ws2_32", "userenv", "ntdll", "bcrypt", "advapi32"]

[lib.unix]
links = ["m", "dl"]
""", {"src/job.cpp": "#include <thread>\n#include <cmath>\n#if defined(__GXX_RTTI) || defined(_CPPRTTI)\n"
                     "#error rtti\n#endif\nint job(double x) {\n  double y = 0;\n"
                     "  std::thread([&] { y = std::sqrt(x); }).join();\n  return (int)y;\n}\n",
              "src/main.cpp": "int job(double);\nint main() { return job(16) - 4; }\n"})
        self.assertOk(self.mud("run", cwd=proj))
