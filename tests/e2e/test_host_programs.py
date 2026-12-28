"""Programs that a build for another system runs on this machine (docs/contracts/toolchain.md,
"Programs that run on this machine"): a library's own, and those of a library it or the project uses.

The other system here is one that CMake is told of beside the toolchain file, `Vendor`, and its
compiler is this machine's with a definition more, TC_FLAVOUR: what a program wrote says which build
of it ran. test_cross.py does the same for systems whose programs do not start here at all."""

import platform
import subprocess
import sys
import unittest

from mudtest import MudTestCase

SYSTEM = platform.system()
VENDOR = """set(CMAKE_SYSTEM_NAME Vendor)
set(CMAKE_SYSTEM_VERSION 1)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/modules")
set(CMAKE_C_COMPILER cc)
set(CMAKE_CXX_COMPILER c++)
set(CMAKE_CXX_FLAGS_INIT "-DTC_FLAVOUR=7")
"""
MAIN = """#include <cstdio>
#include <initializer_list>
#include HEADER
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int project();
int main() { std::printf("%d", TC_FLAVOUR); for (int one : {CALLS}) std::printf(" %d", one); std::puts(""); }
"""
LISTS = """cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES CXX)
find_package(tc-tool REQUIRED)
find_program(WRITER tc-writer REQUIRED)
add_custom_command(OUTPUT project.cpp COMMAND tc-tool::tc-writer project.cpp project)
add_custom_command(OUTPUT found.cpp COMMAND ${WRITER} found.cpp found)
add_executable(app main.cpp project.cpp found.cpp)
target_link_libraries(app PRIVATE tc-tool::tc-tool)
"""


@unittest.skipIf(sys.platform == "win32", "CMake is not told of another system that has cl")
class HostPrograms(MudTestCase):
    def setUp(self):
        super().setUp()
        entries = {}
        for name in ("tc-tool", "tc-tool-user"):
            url, rev = self.lib_repo(name)
            entries[name] = {"version": "1.0.0", "git": url, "rev": rev}
        self.registry(entries)

    def sdk(self):
        """A folder that holds this machine's headers, as the SDK of another system holds its own."""
        if SYSTEM == "Darwin":
            asked = subprocess.run(["xcrun", "--show-sdk-path"], capture_output=True, text=True, check=True)
            return asked.stdout.strip()
        usr = self.tmp / "sdk" / "usr"
        if not usr.exists():
            usr.parent.mkdir()
            usr.symlink_to("/usr")
        return usr

    def app(self, name, dependency, header, calls, lists=None, toolchain=VENDOR):
        if "FIND_ROOT_PATH" not in toolchain:
            toolchain += f'set(CMAKE_FIND_ROOT_PATH "{self.sdk()}")\n'
        files = {
            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n{dependency} = "1"\n'
                        + ('\n[cmake]\nroot = "CMakeLists.txt"\n' if lists else ""),
            ("" if lists else "src/") + "main.cpp": MAIN.replace("HEADER", header).replace("CALLS", calls),
            "vendor.cmake": toolchain,
            "modules/Platform/Vendor.cmake": f"include(Platform/{SYSTEM})\n",
        }
        if lists:
            files["CMakeLists.txt"] = lists
        return self.make_project(name, files)

    def runs(self, proj, expected, *args):
        run = self.mud("run", *args, cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), expected, msg=repr(run))
        return run

    def test_a_librarys_own_programs(self):
        proj = self.app("own", "tc-tool", "<tc_tool.hpp>", "tc_answer(), tc_second()")
        run = self.runs(proj, "7 42 42", "--toolchain", "vendor.cmake")
        self.assertIn("Building tc-second, tc-writer of tc-tool 1.0.0 for this machine", run.err)
        self.assertIn("for Vendor", run.err)
        # Only those programs were built for this machine, and nothing of it stays.
        self.assertEqual(len(self.entries("tc-tool")), 1)
        self.assertEqual([path.name for path in (self.home / "build").iterdir()], [])
        # What the store keeps for the target is the target's.
        (entry,) = self.entries("tc-tool")
        out = self.tmp / "written.cpp"
        subprocess.run([str(entry.path / "bin" / "tc-writer"), str(out), "f"], check=True)
        self.assertIn("return 49;", out.read_text())
        again = self.runs(proj, "7 42 42", "--toolchain", "vendor.cmake")
        self.assertNotIn("tc-writer", again.err)

    def test_with_an_emulator(self):
        # CMake has it start what is named by its target, and leaves out what is named by its file.
        proj = self.app("emulated", "tc-tool", "<tc_tool.hpp>", "tc_answer(), tc_second()", toolchain=VENDOR
                        + 'set(CMAKE_CROSSCOMPILING_EMULATOR "/usr/bin/env;TC=1")\n')
        run = self.runs(proj, "7 49 42", "--toolchain", "vendor.cmake")
        self.assertIn("Building tc-second of tc-tool 1.0.0 for this machine", run.err)

    def test_programs_of_a_library_another_one_uses(self):
        proj = self.app("between", "tc-tool-user", "<tc_tool_user.hpp>", "tc_answer(), tc_user()")
        run = self.runs(proj, "7 42 42", "--toolchain", "vendor.cmake")
        self.assertIn("Building tc-tool 1.0.0 for this machine", run.err)
        self.assertEqual(len(self.entries("tc-tool")), 2)
        self.assertEqual(len(self.entries("tc-tool-user")), 1)
        # Its entry is the one this machine's own build has.
        plain = self.runs(proj, "0 42 42")
        self.assertNotIn("Building tc-tool 1.0.0", plain.err)
        self.assertEqual(len(self.entries("tc-tool")), 2)
        # A second project finds every entry by what the first one recorded.
        second = self.app("second", "tc-tool-user", "<tc_tool_user.hpp>", "tc_answer(), tc_user()",
                          toolchain=(proj / "vendor.cmake").read_text())
        run = self.runs(second, "7 42 42", "--toolchain", "vendor.cmake")
        self.assertNotRegex(run.err, "Building tc-|Resolving")

    def test_programs_the_project_runs(self):
        proj = self.app("wrapped", "tc-tool", "<tc_tool.hpp>", "tc_answer(), project(), found()", LISTS)
        (proj / "main.cpp").write_text("int found();\n" + (proj / "main.cpp").read_text(), encoding="utf-8")
        run = self.runs(proj, "7 42 42 42", "--toolchain", "vendor.cmake")
        self.assertIn("Building tc-tool 1.0.0 for this machine", run.err)
        again = self.runs(proj, "7 42 42 42", "--toolchain", "vendor.cmake")
        self.assertNotIn("Configuring", again.err)
        self.runs(proj, "0 42 42 42")
        # Ninja configures an edited project itself.
        (proj / "CMakeLists.txt").write_text(LISTS + "# edited\n", encoding="utf-8")
        self.runs(proj, "7 42 42 42", "--toolchain", "vendor.cmake")

    @unittest.skipUnless(SYSTEM == "Darwin", "only macOS has a deployment target")
    def test_what_runs_here_is_not_built_for_the_projects_deployment_target(self):
        lists = LISTS.replace("project(app", 'set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")\nproject(app')
        proj = self.app("older", "tc-tool", "<tc_tool.hpp>", "tc_answer(), project(), found()", lists)
        (proj / "main.cpp").write_text("int found();\n" + (proj / "main.cpp").read_text(), encoding="utf-8")
        run = self.runs(proj, "7 42 42 42", "--toolchain", "vendor.cmake")
        self.assertIn("Building tc-tool 1.0.0 for this machine", run.err)
        self.assertNotIn("for the dependencies of", run.err)
        built_for = set()
        for entry in self.entries("tc-tool"):
            shown = subprocess.run(["otool", "-l", str(entry.path / "bin" / "tc-writer")],
                                   capture_output=True, text=True, check=True).stdout.splitlines()
            built_for |= {line.split()[1] for line in shown if line.split()[:1] == ["minos"]}
        self.assertIn(platform.mac_ver()[0].split(".")[0] + ".0", built_for)
        self.assertNotIn("13.0", built_for)
        # The same entry as a build for this machine starts with.
        self.assertNotIn("Building tc-tool 1.0.0 for this machine",
                         self.runs(proj, "7 42 42 42", "--toolchain", "vendor.cmake").err)

    def test_without_a_compiler_for_this_machine(self):
        proj = self.app("alone", "tc-tool", "<tc_tool.hpp>", "tc_answer(), tc_second()")
        env = self.env()
        env["CXX"] = str(self.tmp / "none")
        failed = self.mud("build", "--toolchain", "vendor.cmake", cwd=proj, env=env)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("its build runs a program that it has just built, for Vendor", failed.err)


if __name__ == "__main__":
    unittest.main()
