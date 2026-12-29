"""Programs that a build for another system runs on this machine (docs/contracts/toolchain.md,
"Programs that run on this machine"): a library's own, those of a library it or the project uses, and
the project's own.

The other system here is one that CMake is told of beside the toolchain file, `Vendor`, and its
compiler is this machine's with a definition more, TC_FLAVOUR: what a program wrote says which build
of it ran. test_cross.py does the same for systems whose programs do not start here at all."""

import platform
import shutil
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
class Vendor(MudTestCase):
    def libraries(self, *names):
        entries = {}
        for name in names:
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

    def vendor(self, toolchain=VENDOR):
        """The files that name the other system."""
        if "FIND_ROOT_PATH" not in toolchain:
            toolchain += f'set(CMAKE_FIND_ROOT_PATH "{self.sdk()}")\n'
        return {"vendor.cmake": toolchain, "modules/Platform/Vendor.cmake": f"include(Platform/{SYSTEM})\n"}

    def runs(self, proj, expected, *args):
        run = self.mud("run", *args, cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), expected, msg=repr(run))
        return run


class HostPrograms(Vendor):
    def setUp(self):
        super().setUp()
        self.libraries("tc-tool", "tc-tool-user")

    def app(self, name, dependency, header, calls, lists=None, toolchain=VENDOR):
        files = {
            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n{dependency} = "1"\n'
                        + ('\n[cmake]\nroot = "CMakeLists.txt"\n' if lists else ""),
            ("" if lists else "src/") + "main.cpp": MAIN.replace("HEADER", header).replace("CALLS", calls),
            **self.vendor(toolchain),
        }
        if lists:
            files["CMakeLists.txt"] = lists
        return self.make_project(name, files)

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

    def test_where_the_programs_of_the_target_run_here(self):
        # A file for this machine's system that names another compiler: here this one, with a
        # definition more. Each program is then the one built with it, and is built once.
        compilers = ""
        for language, name in (("C", "cc"), ("CXX", "c++")):
            script = self.tmp / f"other-{name}"
            script.write_text(f'#!/bin/sh\nexec {shutil.which(name)} -DTC_FLAVOUR=7 "$@"\n', encoding="utf-8")
            script.chmod(0o755)
            compilers += f'set(CMAKE_{language}_COMPILER "{script}")\n'
        proj = self.app("same", "tc-tool-user", "<tc_tool_user.hpp>",
                        "tc_answer(), tc_second(), tc_user(), project(), found()", LISTS.replace(
                            "find_package(tc-tool REQUIRED)", "find_package(tc-tool-user REQUIRED)").replace(
                            "PRIVATE tc-tool::tc-tool", "PRIVATE tc-tool-user::tc-tool-user"))
        (proj / "main.cpp").write_text("int found();\n" + (proj / "main.cpp").read_text(), encoding="utf-8")
        (proj / "same.cmake").write_text(f"set(CMAKE_SYSTEM_NAME {SYSTEM})\n{compilers}", encoding="utf-8")

        self.runs(proj, "0 42 42 42 42 42")
        ordinary = {name: {entry.path for entry in self.entries(name)} for name in ("tc-tool", "tc-tool-user")}
        run = self.runs(proj, "7 49 49 49 49 49", "--toolchain", "same.cmake")
        self.assertNotIn("this machine", run.err)
        self.assertFalse((proj / ".mud/host").exists())
        for name, before in ordinary.items():
            self.assertEqual(len(before), 1)
            after = {entry.path for entry in self.entries(name)}
            self.assertEqual(len(after), 2)
            self.assertLess(before, after)
        # Each build goes on with its own.
        for expected, args in (("0 42 42 42 42 42", ()), ("7 49 49 49 49 49", ("--toolchain", "same.cmake"))):
            self.assertNotRegex(self.runs(proj, expected, *args).err, "Building|Configuring")
        if SYSTEM == "Darwin":
            # Another SDK, by its path, is another target.
            (proj / "same.cmake").write_text("set(CMAKE_SYSTEM_NAME Darwin)\nset(CMAKE_OSX_SYSROOT "
                                             f'"{self.linked_sdk()}")\n', encoding="utf-8")
            self.runs(proj, "0 42 42 42 42 42", "--toolchain", "same.cmake")
            self.assertEqual(len(self.entries("tc-tool")), 3)

    def linked_sdk(self):
        link = self.tmp / "Other.sdk"
        link.symlink_to(self.sdk())
        return link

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


CROSS = ("--toolchain", "vendor.cmake")
MOTTO = "Small tools, joined well."


class OwnPrograms(Vendor):
    """Programs that the project builds and runs itself. What each wrote says which build of it ran:
    0 (or 10, 20) for this machine, 7 more for the other system."""

    def motto(self, fixture="motto", toolchain=VENDOR, **files):
        proj = self.project(f"generators/{fixture}")
        for path, text in {**self.vendor(toolchain), **files}.items():
            (proj / path).parent.mkdir(parents=True, exist_ok=True)
            (proj / path).write_text(text, encoding="utf-8")
        return proj

    def edit(self, file, old, new):
        text = file.read_text(encoding="utf-8")
        self.assertIn(old, text)
        file.write_text(text.replace(old, new), encoding="utf-8")

    def test_a_mud_toml_project(self):
        proj = self.motto()
        run = self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        self.assertIn("Configuring motto v0.1.0 (dev) for this machine", run.err)
        self.assertIn("Building bin_embed of motto v0.1.0 for this machine", run.err)
        self.assertRegex(run.err, r"Finished dev for Vendor \S+ in \S+, isolated")
        self.assertEqual(run.err.count("Finished"), 1)
        made = {path.name for path in (proj / ".mud/host/build/dev/bin").iterdir()}
        self.assertEqual(made, {"embed"})
        # The project's own files are about the build that was asked for.
        self.assertNotIn(".mud/host", (proj / "compile_commands.json").read_text(encoding="utf-8"))
        self.assertIn("for Vendor", self.mud("status", cwd=proj).err)

        again = self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        self.assertNotRegex(again.err, "Configuring|Building")
        # An edit of the program, and of what it reads, is one of the build.
        self.edit(proj / "src/bin/embed.cpp", "<< TC_FLAVOUR", "<< TC_FLAVOUR + 1")
        self.runs(proj, f"{MOTTO} (7, 1)", "--bin", "motto", *CROSS)
        (proj / "data/motto.txt").write_text("Less.\n", encoding="utf-8")
        self.runs(proj, "Less. (7, 1)", "--bin", "motto", *CROSS)
        # mud.toml is read again, by both builds.
        with open(proj / "mud.toml", "a", encoding="utf-8") as file:
            file.write('\n[build]\ndefines = ["TC_FLAVOUR=3"]\n')
        self.edit(proj / "vendor.cmake", '"-DTC_FLAVOUR=7"', '""')
        self.runs(proj, "Less. (3, 4)", "--bin", "motto", *CROSS)

        self.assertOk(self.mud("clean", cwd=proj))
        self.assertFalse((proj / ".mud/host").exists())

    def test_the_program_itself_is_run_for_the_target(self):
        proj = self.motto()
        run = self.mud("run", "--bin", "embed", *CROSS, "--", "data/motto.txt", "out.txt", cwd=proj)
        self.assertOk(run)
        self.assertIn("Running .mud/targets/vendor/build/dev/bin/embed", run.err)
        self.assertIn("written_by = 7", (proj / "out.txt").read_text(encoding="utf-8"))

    def test_a_build_for_this_machine_is_as_ever(self):
        same = f"set(CMAKE_SYSTEM_NAME {SYSTEM})\nset(CMAKE_CXX_FLAGS_INIT -DTC_FLAVOUR=7)\n"
        proj = self.motto(**{"same.cmake": same})
        for args, wrote in (((), "(0, 0)"), (("--toolchain", "same.cmake"), "(7, 7)")):
            with self.subTest(args):
                self.runs(proj, f"{MOTTO} {wrote}", "--bin", "motto", *args)
                again = self.mud("-v", "build", *args, cwd=proj)
                self.assertOk(again)
                self.assertNotRegex(again.err, r"Configuring|this machine")
                if not args:
                    self.assertNotRegex(again.err, r"build\.ninja")
        self.assertFalse((proj / ".mud/host").exists())
        # Nor does one for another system change it.
        self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        again = self.runs(proj, f"{MOTTO} (0, 0)", "--bin", "motto")
        self.assertNotRegex(again.err, "Configuring|Building")

    def test_the_file_of_mud_toml_and_release(self):
        proj = self.motto()
        with open(proj / "mud.toml", "a", encoding="utf-8") as file:
            file.write('\n[cmake]\ntoolchain = "vendor.cmake"\n')
        self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", "--release")
        self.assertTrue((proj / ".mud/host/build/release/bin/embed").exists())

    def test_a_cmake_project(self):
        isolated = '[package]\nname = "motto"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n'
        for name, files in (("isolated", {"mud.toml": isolated}), ("open", {})):
            with self.subTest(name):
                proj = self.motto("motto-cmake", **files).rename(self.tmp / name)
                run = self.runs(proj, "7 10 1020", "--bin", "motto", *CROSS)
                self.assertRegex(run.err, r"Building embed, second of \S+.* for this machine")
                again = self.runs(proj, "7 10 1020", "--bin", "motto", *CROSS)
                self.assertNotRegex(again.err, "Configuring|Building")
                self.assertOk(self.mud("test", *CROSS, cwd=proj))
                self.assertFalse((proj / ".mud/host/build/dev/motto").exists())
                # Ninja configures an edited project itself: here with one more program that it runs.
                lists = proj / "CMakeLists.txt"
                self.edit(lists, "add_executable(motto main.cpp first.cpp",
                          "add_executable(third tools/embed.cpp)\n"
                          "add_custom_command(OUTPUT first3.cpp COMMAND third first3.cpp first)\n"
                          "add_executable(motto main.cpp first3.cpp")
                run = self.runs(proj, "7 10 1020", "--bin", "motto", *CROSS)
                self.assertIn("third", run.err)
                self.edit(proj / "tools/embed.cpp", "10 + TC_FLAVOUR", "11 + TC_FLAVOUR")
                self.runs(proj, "7 11 1120", "--bin", "motto", *CROSS)

    def test_a_file_that_only_cmake_was_told_of(self):
        # An open build without libraries does not ask what the file names, until it matters.
        manifest = ('[package]\nname = "motto"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n'
                    'from-machine = ["*"]\ntoolchain = "vendor.cmake"\n')
        for name in ("manifest", "environment"):
            with self.subTest(name):
                proj = self.motto("motto-cmake", **({"mud.toml": manifest} if name == "manifest" else {}))
                proj = proj.rename(self.tmp / name)
                env = self.env()
                if name == "environment":
                    env["CMAKE_TOOLCHAIN_FILE"] = str(proj / "vendor.cmake")
                for again in (False, True):
                    run = self.mud("run", "--bin", "motto", cwd=proj, env=env)
                    self.assertOk(run)
                    self.assertEqual(run.out.strip(), "7 10 1020", msg=repr(run))
                    self.assertEqual("Configuring" in run.err, not again, msg=repr(run))

    def test_a_program_added_later(self):
        # In a file that only CMake reads: each build is configured again for it.
        proj = self.motto()
        self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        script = proj / "build.cmake"
        script.write_text(script.read_text(encoding="utf-8").replace("bin_embed", "late")
                          + 'add_executable(late "${MUD_PROJECT_DIR}/src/bin/embed.cpp")\n', encoding="utf-8")
        run = self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        self.assertIn("Building late of motto v0.1.0 for this machine", run.err)

    def test_a_program_outside_all(self):
        proj = self.motto("motto-cmake")
        with open(proj / "CMakeLists.txt", "a", encoding="utf-8") as file:
            file.write("add_executable(late EXCLUDE_FROM_ALL tools/embed.cpp)\n"
                       "add_custom_command(OUTPUT late.cpp COMMAND late late.cpp first)\n"
                       "add_executable(later EXCLUDE_FROM_ALL main.cpp late.cpp second.cpp)\n")
        self.runs(proj, "7 10 1020", "--bin", "later", *CROSS)

    def test_a_program_that_uses_a_library(self):
        self.libraries("tc-flavour")
        proj = self.motto()
        with open(proj / "mud.toml", "a", encoding="utf-8") as file:
            file.write('\n[dependencies]\ntc-flavour = "1"\n')
        self.edit(proj / "src/bin/embed.cpp", "#include <string>", '#include <string>\n#include "tc_flavour.hpp"')
        self.edit(proj / "src/bin/embed.cpp", "<< TC_FLAVOUR", "<< TC_FLAVOUR + 10 * tc_flavour()")
        run = self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        self.assertIn("Building tc-flavour 1.0.0\n", run.err)
        self.assertIn("Building tc-flavour 1.0.0 for this machine", run.err)
        self.assertEqual(len(self.entries("tc-flavour")), 2)
        # The one for this machine is that of its own build.
        plain = self.runs(proj, f"{MOTTO} (0, 0)", "--bin", "motto")
        self.assertNotIn("Building tc-flavour", plain.err)
        self.assertEqual(len(self.entries("tc-flavour")), 2)
        again = self.runs(proj, f"{MOTTO} (7, 0)", "--bin", "motto", *CROSS)
        self.assertNotRegex(again.err, "Configuring|Building|Resolving")

    def test_a_workspace(self):
        member = self.motto("motto")
        proj = self.make_project("ws", {"mud.toml": '[workspace]\nmembers = ["motto"]\n', **self.vendor()})
        member.rename(proj / "motto")
        self.runs(proj, f"{MOTTO} (7, 0)", "-p", "motto", "--bin", "motto", *CROSS)

    def test_with_an_emulator(self):
        # CMake has it start what is named by its target, and leaves out what is named by its file.
        proj = self.motto("motto-cmake", VENDOR + 'set(CMAKE_CROSSCOMPILING_EMULATOR "/usr/bin/env;TC=1")\n')
        run = self.runs(proj, "7 17 1020", "--bin", "motto", *CROSS)
        self.assertIn("Building second of", run.err)

    def test_what_cannot_be_built_for_this_machine(self):
        only = "if(CMAKE_CROSSCOMPILING)\n  add_executable(embed tools/embed.cpp)\nendif()\n"
        cases = {
            "only-there": ("add_executable(embed tools/embed.cpp)\n", only,
                           "`only-there` has no program `embed` in its build for this machine; it is built for "
                           "this machine because the build of `only-there` for Vendor"),
            "only-here": ("add_executable(embed tools/embed.cpp)\n", only.replace("(CMAKE", "(NOT CMAKE"),
                          "`embed` is no program of the build for Vendor"),
            "its-headers": ("add_executable(embed tools/embed.cpp)\n", "add_executable(embed tools/embed.cpp)\n"
                            "if(NOT CMAKE_CROSSCOMPILING)\n  target_compile_definitions(embed PRIVATE "
                            "TC_FLAVOUR=vendor_only)\nendif()\n",
                            "building `its-headers` failed; it is built for this machine because the build of "
                            "`its-headers` for Vendor"),
        }
        for name, (old, new, message) in cases.items():
            with self.subTest(name):
                proj = self.motto("motto-cmake").rename(self.tmp / name)
                lists = proj / "CMakeLists.txt"
                self.edit(lists, old, new)
                self.edit(lists, "project(motto ", f"project({name} ")
                failed = self.mud("build", *CROSS, cwd=proj)
                self.assertExit(failed, 1)
                self.assertErrorFormat(failed)
                self.assertIn(message, failed.err)

    def test_without_a_compiler_for_this_machine(self):
        proj = self.motto()
        env = self.env()
        env["CXX"] = str(self.tmp / "none")
        failed = self.mud("build", *CROSS, cwd=proj, env=env)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("the build runs a program that it has just built, for Vendor", failed.err)
        self.assertIn("install a compiler for this machine", failed.err)


if __name__ == "__main__":
    unittest.main()
