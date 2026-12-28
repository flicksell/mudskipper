"""A project's toolchain file that names a target: its libraries are built with it, in entries of
their own (docs/contracts/toolchain.md, "A toolchain file that names a target").

The targets here are this machine's own system, named by the toolchain file, and on a Mac its other
processor, so that nothing has to be installed. test_cross.py builds for other systems.

And the build of its own that `--toolchain` gives each file (generated-cmake.md, "Files in the
project")."""

import platform
import shutil
import subprocess
import sys
import unittest

from mudtest import MudTestCase

SYSTEM = platform.system()  # as CMAKE_SYSTEM_NAME has it
ARCH = "arm64" if platform.machine() in ("arm64", "aarch64") else "x86_64"
NAME = f"{'macOS' if SYSTEM == 'Darwin' else SYSTEM} {ARCH}"

# On Linux by names without a folder, as the file of a cross compiler usually has them.
COMPILERS = "" if SYSTEM != "Linux" else "set(CMAKE_C_COMPILER gcc)\nset(CMAKE_CXX_COMPILER g++)\n"
TOOLCHAIN = f"""set(CMAKE_SYSTEM_NAME {SYSTEM})
{COMPILERS}include("${{CMAKE_CURRENT_LIST_DIR}}/flags.cmake")
set(CMAKE_PREFIX_PATH /of-the-project)
set(CMAKE_STAGING_PREFIX /of-the-project)
"""
MAIN = """#include <cstdio>
#include "tc_flavour.hpp"
#ifndef TC_FLAVOUR
#define TC_FLAVOUR 0
#endif
int main() { std::printf("%d %d %s\\n", TC_FLAVOUR, tc_flavour(), tc_processor()); }
"""
CMAKELISTS = """cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES CXX)
find_package(tc-flavour REQUIRED)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE tc-flavour::tc-flavour)
enable_testing()
add_test(NAME runs COMMAND app)
"""


def flags(flavour):
    return f'set(CMAKE_CXX_FLAGS_INIT "-DTC_FLAVOUR={flavour}")\n'


def manifest(cmake="", deps='tc-flavour = "1"'):
    return f'[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n{deps}\n\n[cmake]\n{cmake}'


class ToolchainCase(MudTestCase):
    def setUp(self):
        super().setUp()
        url, rev = self.lib_repo("tc-flavour")
        self.registry({"tc-flavour": {"version": "1.0.0", "git": url, "rev": rev}})

    def app(self, cmake, name="app", **files):
        contents = {
            "CMakeLists.txt": CMAKELISTS,
            "main.cpp": MAIN,
            "mud.toml": manifest('root = "CMakeLists.txt"\n' + cmake),
            "target.cmake": TOOLCHAIN,
            "flags.cmake": flags(7),
        }
        contents.update({key.replace("__", "/").replace("_", "."): text for key, text in files.items()})
        return self.make_project(name, contents)

    def runs(self, proj, expected, **kwargs):
        run = self.mud("run", cwd=proj, **kwargs)
        self.assertOk(run)
        self.assertEqual(run.out.split(), expected.split(), msg=repr(run))
        return run


class ToolchainTarget(ToolchainCase):
    def test_libraries_are_built_with_the_toolchain_file_and_kept_apart(self):
        plain = self.app("", "plain")
        run = self.runs(plain, f"0 0 {ARCH}")
        self.assertNotIn(" for ", run.err.split("Finished")[1].splitlines()[0])
        (without,) = self.entries("tc-flavour")

        proj = self.app('toolchain = "target.cmake"\n')
        run = self.runs(proj, f"7 7 {ARCH}")
        self.assertIn(f"Using the toolchain file `target.cmake`, for {NAME}", run.err)
        self.assertRegex(run.err, rf"Finished dev for {NAME} in \S+, isolated")
        self.assertEqual(len(self.entries("tc-flavour")), 2)
        self.assertIn(without.path, [entry.path for entry in self.entries("tc-flavour")])

        # Nothing to do: nothing is asked of the toolchain file, and the line says the same.
        again = self.mud("-v", "build", cwd=proj)
        self.assertOk(again)
        self.assertRegex(again.err, rf"Finished dev for {NAME} in")
        self.assertNotIn("mud_target", again.err)
        self.assertNotIn("Configuring", again.err)
        status = self.mud("status", cwd=proj)
        self.assertOk(status)
        self.assertIn(f"Using the toolchain file `target.cmake`, for {NAME}", status.err)

        # An edit of a file it includes is another target; the old one comes back with its entry.
        (proj / "flags.cmake").write_text(flags(8), encoding="utf-8")
        self.runs(proj, f"8 8 {ARCH}")
        self.assertEqual(len(self.entries("tc-flavour")), 3)
        (proj / "flags.cmake").write_text(flags(7), encoding="utf-8")
        back = self.runs(proj, f"7 7 {ARCH}")
        self.assertEqual(len(self.entries("tc-flavour")), 3)
        self.assertNotIn("Building tc-flavour", back.err)

        # A copy of the project elsewhere has the same target; one without the file the same entry
        # as ever.
        self.runs(self.app('toolchain = "target.cmake"\n', "elsewhere"), f"7 7 {ARCH}")
        self.runs(self.app("", "plain-again"), f"0 0 {ARCH}")
        self.assertEqual(len(self.entries("tc-flavour")), 3)

    def test_a_mud_toml_project(self):
        proj = self.make_project("native", {
            "mud.toml": manifest('toolchain = "cmake/target.cmake"\n'),
            "src/main.cpp": MAIN,
            "cmake/target.cmake": TOOLCHAIN,
            "cmake/flags.cmake": flags(5) + 'set(CMAKE_EXECUTABLE_SUFFIX_CXX .prg)\n',
        })
        run = self.runs(proj, f"5 5 {ARCH}")
        # The system's own ending of a program's file, as Emscripten's `.js`.
        self.assertIn("Running .mud/build/dev/bin/app.prg\n", run.err)
        self.assertRegex(run.err, rf"Finished dev for {NAME} in")

    def test_an_open_build(self):
        proj = self.app('from-machine = ["*"]\ntoolchain = "target.cmake"\n')
        run = self.runs(proj, f"7 7 {ARCH}")
        self.assertIn(f"Using the toolchain file `target.cmake`, for {NAME}", run.err)

    def test_what_the_file_is_told(self):
        # A variable of the environment and an option that the toolchain file reads reach the
        # libraries, and a value of either is a target of its own.
        text = TOOLCHAIN.replace("include(", 'if(NOT EXISTS "$ENV{TC_SDK}/sdk")\n'
                                 '  message(FATAL_ERROR "no SDK in $ENV{TC_SDK}")\nendif()\ninclude(')
        flavour = 'set(CMAKE_CXX_FLAGS_INIT "-DTC_FLAVOUR=${TC_LEVEL}")\n'
        cmake = 'toolchain = "target.cmake"\n[cmake.options]\nTC_LEVEL = "%d"\n'
        proj = self.app(cmake % 3, target_cmake=text, flags_cmake=flavour)
        env = self.env()
        for name in ("one", "two"):
            (self.tmp / name).mkdir()
            (self.tmp / name / "sdk").touch()
        env["TC_SDK"] = str(self.tmp / "one")
        self.runs(proj, f"3 3 {ARCH}", env=env)
        self.assertEqual(len(self.entries("tc-flavour")), 1)
        (proj / "mud.toml").write_text(manifest('root = "CMakeLists.txt"\n' + cmake % 4), encoding="utf-8")
        self.runs(proj, f"4 4 {ARCH}", env=env)
        self.assertEqual(len(self.entries("tc-flavour")), 2)
        env["TC_SDK"] = str(self.tmp / "two")
        self.runs(proj, f"4 4 {ARCH}", env=env)
        self.assertEqual(len(self.entries("tc-flavour")), 3)
        env["TC_SDK"] = str(self.tmp / "none")
        failed = self.mud("build", cwd=proj, env=env)
        self.assertExit(failed, 1)
        self.assertIn("does not work: no SDK in ", failed.err)

    def test_a_file_that_names_no_target_is_the_projects_alone(self):
        self.runs(self.app("", "plain"), f"0 0 {ARCH}")
        proj = self.app('toolchain = "target.cmake"\n', target_cmake=flags(7) +
                        "set(CMAKE_PREFIX_PATH /of-the-project)\n")
        run = self.runs(proj, f"7 0 {ARCH}")
        self.assertRegex(run.err, r"Finished dev in \S+, isolated")
        self.assertEqual(len(self.entries("tc-flavour")), 1)
        # Until it does.
        (proj / "target.cmake").write_text(TOOLCHAIN, encoding="utf-8")
        self.runs(proj, f"7 7 {ARCH}")

    def test_the_stores_folders_are_found_below_a_root(self):
        # Many files let CMake look below the sysroot alone.
        roots = "set(CMAKE_FIND_ROOT_PATH /nowhere)\n" + "".join(
            f"set(CMAKE_FIND_ROOT_PATH_MODE_{kind} ONLY)\n" for kind in ("LIBRARY", "INCLUDE", "PACKAGE"))
        lists = CMAKELISTS.replace("add_executable", """find_path(BARE NAMES tc_flavour.hpp REQUIRED)
find_library(BARE_LIBRARY NAMES tc-flavour REQUIRED)
add_executable""")
        # A project whose file gives its own CMAKE_PREFIX_PATH keeps that one.
        text = TOOLCHAIN.replace("set(CMAKE_PREFIX_PATH /of-the-project)\n", "")
        proj = self.app('toolchain = "target.cmake"\n', target_cmake=text + roots,
                        CMakeLists_txt=lists)
        self.runs(proj, f"7 7 {ARCH}")

    @unittest.skipIf(sys.platform == "win32", "the emulator here is a shell script")
    def test_programs_run_through_the_emulator(self):
        proj = self.app('toolchain = "target.cmake"\n', target_cmake=TOOLCHAIN +
                        'set(CMAKE_CROSSCOMPILING_EMULATOR "${CMAKE_CURRENT_LIST_DIR}/emulate;--with")\n')
        emulator = proj / "emulate"
        emulator.write_text(f'#!/bin/sh\necho "$1" >> "{self.tmp}/emulated"\nshift\nexec "$@"\n')
        emulator.chmod(0o755)
        self.runs(proj, f"7 7 {ARCH}")
        self.assertOk(self.mud("test", cwd=proj))
        self.assertEqual((self.tmp / "emulated").read_text(), "--with\n" * 2)

    def test_a_library_with_its_own_build_system_is_refused(self):
        url, rev = self.lib_repo("be-commands")
        recipe = {"tools": ["sh", "make"], "configure": [["sh", "{source}/configure"]],
                  "build": [["make"]], "install": [["make", "install"]]}
        entry = {"version": "1.0.0", "git": url, "rev": rev, "build": "commands"}
        self.registry({"be-commands": {**entry, "commands": recipe}})
        proj = self.app('toolchain = "target.cmake"\n')
        (proj / "mud.toml").write_text(
            manifest('root = "CMakeLists.txt"\ntoolchain = "target.cmake"\n', 'be-commands = "1"'),
            encoding="utf-8")
        def refused():
            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            self.assertErrorFormat(failed, require_help=True)
            self.assertIn("`be-commands` is built by its own build system, which mud cannot aim at "
                          f"{NAME} yet", failed.err)
        # A `configure` by hand, as FFmpeg's, does not take the options of autoconf's.
        refused()
        recipe["configure"] = [["make", "-f", "{source}/Makefile", "configure"]]
        self.registry({"be-commands": {**entry, "commands": recipe}})
        shutil.rmtree(self.home / "src")
        refused()
        self.assertEqual(list((self.home / "src").glob("be-commands-*")), [])

    def recipe_app(self, name, target, build="autotools", emulator="", **recipe):
        """A project whose library a recipe for a build system of its own builds."""
        lib = {"autotools": "newt", "meson": "eel"}[build]
        if not hasattr(self, "_libs"):
            self._libs = {}
        if lib not in self._libs:
            self._libs[lib] = self.lib_repo(f"sh-{lib}")
        url, rev = self._libs[lib]
        self.registry({lib: {"version": "1.0.5", "git": url, "rev": rev, "build": build, **recipe}})
        return self.make_project(name, {
            "mud.toml": manifest('toolchain = "target.cmake"\n', f'{lib} = "1"'),
            "target.cmake": target,
            "src/main.cpp": f'#include <cstdio>\n#include <{lib}.h>\nint main() {{ std::printf("' + (
                '%d %d %s\\n", newt_flavour(), newt_measured(), newt_processor()' if lib == "newt"
                else '%d\\n", eel_flavour()') + "); }\n"})

    @unittest.skipIf(sys.platform == "win32", "a configure script needs a Unix shell")
    def test_an_autotools_recipe(self):
        flavour = 'set(CMAKE_C_FLAGS_INIT "-DNEWT_FLAVOUR=%s")\n'
        plain = TOOLCHAIN.replace('include("${CMAKE_CURRENT_LIST_DIR}/flags.cmake")\n', "")
        self.runs(self.recipe_app("app", plain + flavour % 7), f"7 0 {ARCH}")
        self.runs(self.recipe_app("again", plain + flavour % 7), f"7 0 {ARCH}")
        self.assertEqual(len(self.entries("newt")), 1)
        self.runs(self.recipe_app("other", plain + flavour % 8), f"8 0 {ARCH}")
        self.assertEqual(len(self.entries("newt")), 2)

    @unittest.skipIf(sys.platform == "win32" or not shutil.which("meson"), "needs Meson, and Linux or macOS")
    def test_a_meson_recipe(self):
        plain = TOOLCHAIN.replace('include("${CMAKE_CURRENT_LIST_DIR}/flags.cmake")\n', "")
        self.runs(self.recipe_app("app", plain + 'set(CMAKE_C_FLAGS_INIT "-DEEL_FLAVOUR=7")\n', "meson"), "7")

    @unittest.skipUnless(SYSTEM == "Darwin" and ARCH == "arm64", "needs a Mac with Apple silicon")
    def test_recipes_for_the_other_processor_of_a_mac(self):
        target = ('set(CMAKE_OSX_ARCHITECTURES x86_64)\n'
                  'set(CMAKE_C_FLAGS_INIT "-DNEWT_FLAVOUR=7 -DEEL_FLAVOUR=7")\n')
        emulator = 'set(CMAKE_CROSSCOMPILING_EMULATOR "/usr/bin/arch;-x86_64")\n'
        self.runs(self.recipe_app("app", target), "7 0 x86_64")
        measures = {"commands": {"args": ["--with-measure"]}}
        proj = self.recipe_app("measures", target, **measures)
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("its configure runs a program that it has just built, for macOS x86_64, which this machine "
                      "cannot start: set CMAKE_CROSSCOMPILING_EMULATOR in ", failed.err)
        self.runs(self.recipe_app("measured", target + emulator, **measures), "7 7 x86_64")
        if shutil.which("meson"):
            proj = self.recipe_app("meson", target, "meson")
            self.runs(proj, "7")
        proj = self.recipe_app("two", 'set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")\n')
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("can aim at one processor only", failed.err)

    @unittest.skipUnless(SYSTEM == "Darwin" and ARCH == "arm64", "needs a Mac with Apple silicon")
    def test_the_other_processor_of_a_mac(self):
        proj = self.app('toolchain = "target.cmake"\n',
                        target_cmake="set(CMAKE_OSX_ARCHITECTURES x86_64)\n" + flags(7))
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertRegex(built.err, r"Finished dev for macOS x86_64 in")
        (entry,) = self.entries("tc-flavour")
        for file in (entry.path / "lib" / "libtc-flavour.a", proj / ".mud/build/dev/app"):
            archs = subprocess.run(["lipo", "-archs", str(file)], capture_output=True, text=True)
            self.assertEqual(archs.stdout.strip(), "x86_64")

    @unittest.skipUnless(sys.platform == "win32", "needs Windows")
    def test_paths_with_backslashes_and_spaces(self):
        sdk = self.tmp / "an sdk"
        (sdk / "root").mkdir(parents=True)
        native = str(sdk).replace("\\", "\\\\")
        proj = self.app('toolchain = "target.cmake"\n', name="a project",
                        target_cmake=TOOLCHAIN + f'set(CMAKE_FIND_ROOT_PATH "{native}\\\\root")\n'
                        "set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE BOTH)\n")
        self.runs(proj, f"7 7 {ARCH}")

    @unittest.skipUnless(sys.platform == "win32", "needs Windows")
    def test_a_processor_visual_studio_has_no_compiler_for(self):
        proj = self.app('toolchain = "target.cmake"\n',
                        target_cmake="set(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR mips)\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 2)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("does not work: Visual Studio has no compiler for the processor mips", failed.err)

    def test_a_workspace_has_none(self):
        proj = self.make_project("ws", {
            "mud.toml": '[workspace]\nmembers = ["a"]\n',
            "a/mud.toml": '[package]\nname = "a"\nversion = "0.1.0"\n\n[cmake]\ntoolchain = "t.cmake"\n',
            "a/src/main.cpp": "int main() {}\n",
            "a/t.cmake": TOOLCHAIN,
        })
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 2)
        self.assertIn("a package of a workspace cannot have `cmake.toolchain`", failed.err)


class ToolchainFlag(ToolchainCase):
    """`--toolchain`: a build for that file alone, in a folder of its own."""

    def quiet(self, run):
        """A build that had nothing to do but ask Ninja."""
        self.assertOk(run)
        for word in ("Configuring", "Building tc-flavour", "Resolving"):
            self.assertNotIn(word, run.err)
        return run

    def test_builds_stand_side_by_side(self):
        proj = self.app("", second__flags_cmake=flags(9))
        (proj / "other").mkdir()
        (proj / "other" / "target.cmake").write_text(TOOLCHAIN.replace("/flags.cmake", "/../second/flags.cmake"),
                                                     encoding="utf-8")
        self.runs(proj, f"0 0 {ARCH}")
        run = self.mud("run", "--toolchain", "target.cmake", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.split(), f"7 7 {ARCH}".split(), msg=repr(run))
        self.assertIn(f"Using the toolchain file `target.cmake`, for {NAME}", run.err)
        self.assertRegex(run.err, rf"Finished dev for {NAME} in \S+, isolated")
        self.assertIn("Running .mud/targets/target/build/dev/app", run.err)
        self.assertEqual(len(self.entries("tc-flavour")), 2)
        status = self.mud("status", cwd=proj)
        self.assertOk(status)
        self.assertIn(f"Using the toolchain file `target.cmake`, for {NAME}", status.err)
        self.assertIn("tc-flavour", status.out)
        commands = (proj / "compile_commands.json").read_text(encoding="utf-8")
        self.assertIn(".mud/targets/target/build/dev", commands.replace("\\", "/"))

        # A second file of the same name, given from another folder, is another build.
        run = self.mud("run", "--toolchain", "target.cmake", cwd=proj / "other")
        self.assertOk(run)
        self.assertEqual(run.out.split(), f"9 9 {ARCH}".split(), msg=repr(run))
        self.assertIn("Running .mud/targets/target-2/build/dev/app", run.err)

        # Going from one to another does nothing at all.
        again = self.quiet(self.mud("-v", "build", cwd=proj))
        self.assertNotIn(" for ", again.err.split("Finished")[1].splitlines()[0])
        self.assertNotIn("mud_target", again.err)
        status = self.mud("status", cwd=proj)
        self.assertNotIn("toolchain file", status.err)
        again = self.quiet(self.mud("-v", "build", "--toolchain=target.cmake", cwd=proj))
        self.assertRegex(again.err, rf"Finished dev for {NAME} in")
        self.assertNotIn("mud_target", again.err)
        self.assertOk(self.mud("test", "--toolchain", str(proj / "target.cmake"), cwd=proj))
        self.assertEqual(len(self.entries("tc-flavour")), 3)

        self.assertOk(self.mud("clean", cwd=proj))
        self.assertFalse((proj / ".mud" / "targets").exists())
        self.assertFalse((proj / "compile_commands.json").exists())

    def test_it_takes_the_place_of_the_key(self):
        proj = self.app('toolchain = "missing.cmake"\n')
        run = self.mud("run", "--release", "--toolchain", "target.cmake", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.split(), f"7 7 {ARCH}".split(), msg=repr(run))

    def test_a_mud_toml_project_a_workspace_and_an_open_build(self):
        native = self.make_project("native", {
            "mud.toml": manifest().replace("[cmake]\n", ""), "src/main.cpp": MAIN,
            "target.cmake": TOOLCHAIN, "flags.cmake": flags(5)})
        workspace = self.make_project("ws", {
            "mud.toml": '[workspace]\nmembers = ["a"]\n', "a/src/main.cpp": MAIN,
            "a/mud.toml": manifest().replace("[cmake]\n", ""),
            "target.cmake": TOOLCHAIN, "flags.cmake": flags(5)})
        opened = self.app('from-machine = ["*"]\n', "open", flags_cmake=flags(5))
        for proj, args in ((native, ()), (workspace, ("-p", "app")), (opened, ())):
            with self.subTest(proj.name):
                self.assertOk(self.mud("build", cwd=proj))
                run = self.mud("run", *args, "--toolchain", "target.cmake", cwd=proj)
                self.assertOk(run)
                self.assertEqual(run.out.split(), f"5 5 {ARCH}".split(), msg=repr(run))
                self.quiet(self.mud("build", cwd=proj))
                self.quiet(self.mud("build", "--toolchain", "target.cmake", cwd=proj))
        self.assertEqual(len(self.entries("tc-flavour")), 2)

    def test_a_project_without_dependencies_or_a_mud_toml(self):
        proj = self.make_project("plain", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\nadd_executable(app main.cpp)\n",
            "main.cpp": "int main() {}\n", "target.cmake": TOOLCHAIN, "flags.cmake": flags(5)})
        for args in (("build",), ("run",), ("status",)):
            ran = self.mud(*args, *(() if args == ("status",) else ("--toolchain", "target.cmake")), cwd=proj)
            self.assertOk(ran)
            self.assertIn(f"for {NAME}", ran.err)

    def test_a_file_that_is_not_there(self):
        proj = self.app("")
        failed = self.mud("build", "--toolchain", "no.cmake", cwd=proj)
        self.assertExit(failed, 2)
        self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`--toolchain` names `no.cmake`, which is not a file", failed.err)
        self.assertFalse((proj / ".mud").exists())


if __name__ == "__main__":
    unittest.main()
