"""End-to-end tests: libraries that mud does not build (manifest.md, "Libraries that `mud` does not
build"), and what build.cmake may do (generated-cmake.md). The "machine" is a folder of the test's own
with a CMake package, a .pc file, a library with only a name and a shared one."""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from mudtest import MudTestCase

WINDOWS = sys.platform == "win32"
SYSTEM = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")

# Builds the libraries: each returns a number of its own.
MAKER = """\
cmake_minimum_required(VERSION 3.20)
project(maker CXX)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/out")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/out")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/out")
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
set(CMAKE_DEBUG_POSTFIX "")
foreach(item leaf:basic_leaf_value:7 widget:widget_value:11 piped:piped_value:13 bare:bare_value:17)
  string(REPLACE ":" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 function)
  list(GET item 2 value)
  file(WRITE "${CMAKE_BINARY_DIR}/${name}.cpp" "int ${function}() { return ${value}; }\\n")
  add_library(${name} STATIC "${CMAKE_BINARY_DIR}/${name}.cpp")
endforeach()
foreach(item vendor:19 vendord:23)
  string(REPLACE ":" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 value)
  file(WRITE "${CMAKE_BINARY_DIR}/${name}.cpp" "int vendor_value() { return ${value}; }\\n")
  add_library(${name} SHARED "${CMAKE_BINARY_DIR}/${name}.cpp")
endforeach()
"""

HEADERS = {
    "include/basic_leaf.hpp": "#pragma once\nint basic_leaf_value();\n",
    "include/widget.hpp": "#pragma once\nint widget_value();\n",
    "include/piped.hpp": "#pragma once\nint piped_value();\n",
    "include/bare.hpp": "#pragma once\nint bare_value();\n",
}

LEAF_CONFIG = """\
if(TARGET basic-leaf::basic-leaf)
  return()
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_library(basic-leaf::basic-leaf STATIC IMPORTED)
set_target_properties(basic-leaf::basic-leaf PROPERTIES
  IMPORTED_LOCATION "${root}/lib/@leaf@" INTERFACE_INCLUDE_DIRECTORIES "${root}/include")
set(basic-leaf_VERSION 1.7)
"""

# Two libraries and a component: nothing in it is named after the package.
KIT_CONFIG = """\
if(TARGET Kit::widget)
  return()
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_library(Kit::widget STATIC IMPORTED)
set_target_properties(Kit::widget PROPERTIES
  IMPORTED_LOCATION "${root}/lib/@widget@" INTERFACE_INCLUDE_DIRECTORIES "${root}/include")
add_library(Kit::other INTERFACE IMPORTED)
set(KIT_WORD "kit")
"""

PIPED_PC = """\
prefix=@root@
Name: piped
Description: a module
Version: 2.5
Cflags: -I${prefix}/include
Libs: -L${prefix}/lib -lpiped
"""

VALUES = {"basic_leaf.hpp": "basic_leaf_value", "widget.hpp": "widget_value",
          "piped.hpp": "piped_value", "bare.hpp": "bare_value", "vendor.hpp": "vendor_value"}


def main_of(*headers):
    includes = "".join(f"#include <{header}>\n" for header in headers)
    calls = "".join(f'  std::printf("%d\\n", {VALUES[header]}());\n' for header in headers)
    return f"{includes}#include <cstdio>\nint main() {{\n{calls}}}\n"


def manifest(entries, rest="", name="app"):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 17\n\n[dependencies]\n{entries}\n{rest}'


class FromMachine(MudTestCase):
    made = None  # the folder with the built libraries, for all tests of the file

    @classmethod
    def tearDownClass(cls):
        super().tearDownClass()
        if FromMachine.made:
            FromMachine.made.cleanup()
            FromMachine.made = None

    def setUp(self):
        super().setUp()
        if FromMachine.made is None:
            maker = self.make_project("maker", {"CMakeLists.txt": MAKER})
            self.assertOk(self.mud("build", cwd=maker))
            FromMachine.made = tempfile.TemporaryDirectory(prefix="mudtest-machine-")
            shutil.copytree(maker / "out", FromMachine.made.name, dirs_exist_ok=True)
        self.libraries = {}
        for file in Path(FromMachine.made.name).iterdir():
            if file.suffix in (".a", ".lib", ".so", ".dylib"):
                self.libraries[re.sub("^lib", "", file.stem)] = file
        files = dict(HEADERS)
        files["lib/cmake/basic-leaf/basic-leaf-config.cmake"] = LEAF_CONFIG.replace(
            "@leaf@", self.libraries["leaf"].name)
        files["lib/cmake/Kit/KitConfig.cmake"] = KIT_CONFIG.replace(
            "@widget@", self.libraries["widget"].name)
        self.machine = self.make_project("machine", files)
        (self.machine / "lib/pkgconfig").mkdir()
        (self.machine / "lib/pkgconfig/piped.pc").write_text(
            PIPED_PC.replace("@root@", self.machine.as_posix()), encoding="utf-8")
        for name in ("leaf", "widget", "piped", "bare"):
            shutil.copy(self.libraries[name], self.machine / "lib")
        url, rev = self.lib_repo("basic-leaf")
        mid_url, mid_rev = self.lib_repo("basic-mid")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev},
                       "basic-mid": {"version": "1.0.0", "git": mid_url, "tag": "v1", "rev": mid_rev}})

    def env(self):
        env = super().env()
        if getattr(self, "machine", None):
            env["CMAKE_PREFIX_PATH"] = str(self.machine)
            env["PKG_CONFIG_PATH"] = str(self.machine / "lib" / "pkgconfig")
        return env

    def app(self, entries, *headers, rest="", name="app", files=None):
        return self.make_project(name, {
            "mud.toml": manifest(entries, rest, name), "src/main.cpp": main_of(*headers),
            **(files or {})})

    def runs(self, project, *values, ending=None, env=None):
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out.split(), [str(value) for value in values], msg=repr(ran))
        if ending is not None:
            self.assertRegex(ran.err, rf"Finished dev in [0-9.]+s{re.escape(ending)}\n", msg=repr(ran))
        return ran

    def fails(self, project, *texts, code=1, env=None):
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, code)
        self.assertErrorFormat(failed, require_help=True)
        for text in texts:
            self.assertIn(text, failed.err, msg=repr(failed))
        return failed

    def row(self, project, name):
        status = self.mud("status", cwd=project)
        self.assertOk(status)
        rows = [line for line in status.out.splitlines() if line.split()[0] == name]
        self.assertEqual(len(rows), 1, msg=repr(status))
        return rows[0], status

    # --- The kinds of entry -------------------------------------------------------------------

    def test_a_library_of_the_index_is_taken_from_the_machine_and_switched_to_the_built_one(self):
        proj = self.app("", "basic_leaf.hpp")
        added = self.mud("add", "basic-leaf", "--from-machine", cwd=proj)
        self.assertOk(added)
        self.assertStatusLine(added, "Note")
        self.assertIn("Adding basic-leaf from this machine to dependencies\n", added.err)
        self.assertIn("Note `mud add basic-leaf` has mud build basic-leaf 1.0.0 for this project "
                      "instead, which is the same on every machine\n", added.err)
        self.assertIn("basic-leaf = { from-machine = true }\n", (proj / "mud.toml").read_text("utf-8"))
        again = self.mud("add", "basic-leaf", "--from-machine", cwd=proj)
        self.assertOk(again)
        self.assertIn("Keeping basic-leaf from this machine in dependencies", again.err)

        ran = self.runs(proj, 7, ending=", isolated but for 1")
        self.assertIn("Using basic-leaf from this machine: `mud add basic-leaf` has mud build it "
                      "instead\n", ran.err)
        self.assertFalse((proj / "mud.lock").exists())
        self.assertEqual(self.entries("basic-leaf"), [])
        # The count at every build; the remark after a configure only.
        ran = self.runs(proj, 7, ending=", isolated but for 1")
        self.assertNotIn("Using", ran.err)
        self.assertNotIn("Configuring", ran.err)
        row, status = self.row(proj, "basic-leaf")
        self.assertRegex(row, r"this machine: .*machine.* \(1\.7\), not isolated +mud add basic-leaf$")
        self.assertEqual(len(status.out.splitlines()), 2, msg=repr(status))
        tree = self.mud("tree", cwd=proj)
        self.assertOk(tree)
        self.assertEqual(tree.out, "app v0.1.0\n  basic-leaf (from this machine)\n")
        self.assertNotIn("warning", tree.err)

        added = self.mud("add", "basic-leaf", cwd=proj)
        self.assertOk(added)
        self.assertIn("Adding basic-leaf 1.0.0 to dependencies, in place of this machine's\n", added.err)
        self.assertNotIn("from-machine", (proj / "mud.toml").read_text("utf-8"))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertNotEqual(ran.out, "7\n")
        self.assertRegex(ran.err, r"Finished dev in [0-9.]+s, isolated\n")
        # Not the reverse: the machine's copy never silently takes the place of the built one.
        refused = self.mud("add", "basic-leaf", "--from-machine", cwd=proj)
        self.assertExit(refused, 2)
        self.assertIn("mud remove basic-leaf", refused.err)

    def test_a_cmake_package_the_index_does_not_know(self):
        kit = "from-machine = true, find = [\"Kit\"]"
        proj = self.app(f"kit = {{ {kit}, targets = [\"Kit::widget\"] }}", "widget.hpp", files={
            # What the package sets is there for build.cmake.
            "build.cmake": 'if(NOT KIT_WORD STREQUAL "kit")\n  message(FATAL_ERROR "no word")\nendif()\n'})
        ran = self.runs(proj, 11, ending=", isolated but for 1")
        self.assertNotIn("Using", ran.err)  # mud could not build it: the plain count
        row, _ = self.row(proj, "kit")
        self.assertRegex(row, r"not isolated$")
        (proj / "mud.toml").write_text(manifest(f"kit = {{ {kit}, components = [\"widget\"] }}"), "utf-8")
        self.runs(proj, 11)
        (proj / "mud.toml").write_text(manifest(f"kit = {{ {kit} }}"), "utf-8")
        self.fails(proj, "which targets of the CMake package `Kit` to link is not known",
                   "`Kit::widget` and `Kit::other`")
        (proj / "mud.toml").write_text(manifest(f"kit = {{ {kit}, targets = [\"Kit::widget\", \"Kit::none\"] }}"), "utf-8")
        self.fails(proj, "the CMake package `Kit` has no target `Kit::none`", "`Kit::widget` and `Kit::other`")
        (proj / "mud.toml").write_text(
            manifest('kit = { from-machine = true, find = ["NoKit", "Kit"], targets = ["Kit::widget"] }'),
            "utf-8")
        self.runs(proj, 11)  # the first that is there

    def test_what_is_not_there_is_an_error_that_says_what_to_do(self):
        proj = self.app('kit = { from-machine = true, find = ["NoKit"] }', "widget.hpp")
        failed = self.fails(proj, "this machine has no `kit`: CMake finds no package `NoKit`",
                            "CMAKE_PREFIX_PATH")
        self.assertNotIn("CMake Error", failed.err)
        self.assertNotIn("mud add", failed.err)
        (proj / "mud.toml").write_text(manifest("basic-leaf = { from-machine = true }"), "utf-8")
        shutil.rmtree(self.machine / "lib/cmake/basic-leaf")
        self.fails(proj, "this machine has no `basic-leaf`", "`basic-leaf`",
                   "or have mud build it, which needs nothing of the machine: `mud add basic-leaf`")
        (proj / "mud.toml").write_text(manifest('x = { from-machine = true, libs = ["nolib"] }'), "utf-8")
        self.fails(proj, "this machine has no `x`: there is no library `nolib`")
        (proj / "mud.toml").write_text(
            manifest('x = { from-machine = true, pkg-config = ["piped", "nomodule"] }'), "utf-8")
        self.fails(proj, "this machine has no `x`: pkg-config finds no module `nomodule`")
        (proj / "mud.toml").write_text(manifest("nowhere = { from-machine = true }"), "utf-8")
        self.fails(proj, "the index does not know how it is found", 'find = ["..."]', code=2)

    def test_a_pkg_config_module_and_a_library_with_only_a_name(self):
        proj = self.app('bare = { from-machine = true, libs = ["bare"] }', "piped.hpp", "bare.hpp")
        added = self.mud("add", "piped", "--from-machine", cwd=proj)
        self.assertOk(added)
        self.assertNotIn("Note", added.err)
        self.assertIn('piped = { from-machine = true, pkg-config = ["piped"] }\n',
                      (proj / "mud.toml").read_text("utf-8"))
        self.runs(proj, 13, 17, ending=", isolated but for 2")
        row, _ = self.row(proj, "piped")
        self.assertIn("(2.5), not isolated", row)
        unknown = self.mud("add", "nothing", "--from-machine", cwd=proj)
        self.assertExit(unknown, 2)
        self.assertIn('pkg-config = ["..."]', unknown.err)

    @unittest.skipUnless(WINDOWS, "elsewhere the program has the library's folder in it")
    def test_a_program_finds_the_dll_of_a_library_of_this_machine(self):
        """As installers lay them out: the import library in lib, the DLL in bin, on no PATH."""
        (self.machine / "bin").mkdir()
        made = Path(FromMachine.made.name)
        shutil.copy(made / "vendor.dll", self.machine / "bin")
        shutil.copy(made / "vendor.lib", self.machine / "lib")
        (self.machine / "include/vendor.hpp").write_text("#pragma once\nint vendor_value();\n", "utf-8")
        proj = self.app('vendor = { from-machine = true, libs = ["vendor"] }', "vendor.hpp", files={
            "tests/value.cpp": "#include <vendor.hpp>\nint main() { return vendor_value() == 19 ? 0 : 1; }\n"})
        self.runs(proj, 19, ending=", isolated but for 1")
        self.assertOk(self.mud("test", cwd=proj))

    def test_a_library_of_the_platform_is_isolated_and_one_of_other_systems_is_left_out(self):
        name = {"windows": "ws2_32", "macos": "CoreFoundation", "linux": "m"}[SYSTEM]
        other = "macos" if SYSTEM != "macos" else "windows"
        entries = (f'here = {{ from-machine = true, {SYSTEM} = {{ libs = ["{name}"] }} }}\n'
                   f'there = {{ from-machine = true, {other} = {{ libs = ["nolib"] }} }}\n')
        proj = self.app(entries)
        self.runs(proj, ending=", isolated")
        row, _ = self.row(proj, "here")
        self.assertRegex(row, r"^here +the platform$")
        row, _ = self.row(proj, "there")
        self.assertIn(f"not used here: mud.toml says how for {other} only", row)

    # --- Prebuilt files -----------------------------------------------------------------------

    def sdk(self, folder):
        """A vendor's SDK: headers, and a release and a debug build of a shared library."""
        for kind, name in (("release", "vendor"), ("debug", "vendord")):
            (folder / kind).mkdir(parents=True)
            for file in Path(FromMachine.made.name).iterdir():
                if re.fullmatch(rf"(lib)?{name}\.(so|dylib|lib|dll)", file.name):
                    shutil.copy(file, folder / kind)
        (folder / "inc").mkdir()
        (folder / "inc/vendor.hpp").write_text(
            f"#pragma once\n{'__declspec(dllimport) ' if WINDOWS else ''}int vendor_value();\n", "utf-8")
        listed = {kind: ", ".join(f'"{kind}/{file.name}"' for file in sorted((folder / kind).iterdir()))
                  for kind in ("release", "debug")}
        return f"include = [\"inc\"]\n\n[dependencies.vendor.{SYSTEM}]\nlibs = [{listed['release']}]\n", \
            f"debug-libs = [{listed['debug']}]\n"

    def by_hand(self, project, profile):
        program = project / ".mud/build" / profile / "bin" / ("app.exe" if WINDOWS else "app")
        env = {k: v for k, v in os.environ.items() if not re.match(r"(LD|DYLD)_|MUD_", k)}
        ran = subprocess.run([str(program)], cwd=self.tmp, env=env, capture_output=True, text=True,
                             timeout=60)
        self.assertEqual(ran.returncode, 0, msg=repr(ran))
        return ran.stdout

    def test_a_prebuilt_library_in_the_project(self):
        proj = self.app("", "vendor.hpp")
        libs, debug = self.sdk(proj / "third_party/vendor")
        (proj / "mud.toml").write_text(
            manifest(f'[dependencies.vendor]\npath = "third_party/vendor"\n{libs}'), "utf-8")
        self.runs(proj, 19, ending=", isolated, with 1 prebuilt")
        self.assertEqual(self.by_hand(proj, "dev"), "19\n")
        row, _ = self.row(proj, "vendor")
        self.assertRegex(row, r"^vendor +prebuilt: third_party/vendor$")
        tree = self.mud("tree", cwd=proj)
        self.assertIn("vendor (prebuilt)\n", tree.out)
        # A library of its own for the debug build.
        with open(proj / "mud.toml", "a", encoding="utf-8") as text:
            text.write(debug)
        self.runs(proj, 23)
        self.assertOk(self.mud("build", "--release", cwd=proj))
        self.assertEqual(self.by_hand(proj, "release"), "19\n")
        # One that is gone is named.
        shutil.rmtree(proj / "third_party/vendor/debug")
        self.fails(proj, "`vendor` has no `debug/", f"[dependencies.vendor.{SYSTEM}]")

    def test_a_prebuilt_library_where_a_variable_says(self):
        proj = self.app("", "vendor.hpp")
        sdk = self.tmp / "an sdk"
        libs, _ = self.sdk(sdk)
        (proj / "mud.toml").write_text(
            manifest(f'[dependencies.vendor]\npath = "$env{{VENDOR_SDK}}"\n{libs}'), "utf-8")
        self.fails(proj, "the folder of `vendor` is `$env{VENDOR_SDK}`, and VENDOR_SDK is not set")
        env = self.env()
        env["VENDOR_SDK"] = str(sdk)
        self.runs(proj, 19, ending=", isolated but for 1", env=env)
        # The folder has a space in its name, which is no reason to link again.
        self.assertNotIn("Building", self.runs(proj, 19, env=env).err)
        env["VENDOR_SDK"] = str(self.tmp / "nowhere")
        self.fails(proj, "the folder of `vendor` does not exist", env=env)

    # --- One name, one source -----------------------------------------------------------------

    def test_nothing_that_mud_builds_is_built_against_one(self):
        proj = self.app('basic-mid = "1.0.0"\n', "basic_leaf.hpp")
        self.assertOk(self.mud("build", cwd=proj))
        (before,) = self.entries("basic-mid")
        (proj / "mud.toml").write_text(
            manifest('basic-mid = "1.0.0"\nkit = { from-machine = true, find = ["Kit"], '
                     'targets = ["Kit::widget"] }'), "utf-8")
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertRegex(built.err, r"Finished dev in [0-9.]+s, isolated but for 1\n")
        self.assertEqual([entry.path for entry in self.entries("basic-mid")], [before.path])
        (proj / "mud.toml").write_text(
            manifest('basic-mid = "1.0.0"\nbasic-leaf = { from-machine = true }'), "utf-8")
        self.fails(proj, "`basic-mid` needs `basic-leaf`, which mud.toml takes from this machine",
                   "`mud add basic-leaf`", "basic-mid = { from-machine = true }", code=2)

    def test_the_same_library_under_another_name_is_an_error_too(self):
        for entry in ('leaf = { from-machine = true, find = ["basic-leaf"] }',
                      'leaf = { from-machine = true, libs = ["basic-leaf"] }'):
            with self.subTest(entry):
                proj = self.app(f'basic-mid = "1.0.0"\n{entry}', "basic_leaf.hpp")
                self.fails(proj, "`leaf` is `basic-leaf` of this machine, and this build has `basic-leaf` "
                                 "of the `basic-leaf` that mud builds", "remove the entry `leaf`", code=2)

    def test_an_entry_in_an_existing_cmake_project(self):
        proj = self.app("basic-leaf = { from-machine = true }", "basic_leaf.hpp",
                        rest='[[bin]]\nname = "app"\nmain = "src/main.cpp"\n[cmake]\nroot = "CMakeLists.txt"\n', files={
                            # The project's own CMake may look it up as well.
                            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(own CXX)\n"
                                              "find_package(basic-leaf REQUIRED)\n"
                                              "add_executable(own src/main.cpp)\n"
                                              "target_link_libraries(own PRIVATE basic-leaf::basic-leaf)\n"})
        for name in ("app", "own"):
            ran = self.mud("run", "--bin", name if name == "own" else "bin_app", cwd=proj)
            self.assertOk(ran)
            self.assertEqual(ran.out, "7\n")
            self.assertRegex(ran.err, r"Finished dev in [0-9.]+s, isolated but for 1\n")

    def test_one_of_some_profiles_only(self):
        proj = self.app("", files={"src/main.cpp": """\
#include <cstdio>
#if __has_include(<basic_leaf.hpp>)
#include <basic_leaf.hpp>
int main() { std::printf("%d\\n", basic_leaf_value()); }
#else
int main() { std::puts("without"); }
#endif
"""})
        added = self.mud("add", "basic-leaf", "--from-machine", "--profile", "dev", cwd=proj)
        self.assertOk(added)
        self.assertIn('basic-leaf = { from-machine = true, profiles = ["dev"] }\n',
                      (proj / "mud.toml").read_text("utf-8"))
        for _ in range(2):  # from one profile to the other and back
            self.runs(proj, 7, ending=", isolated but for 1")
            ran = self.mud("run", "--release", cwd=proj)
            self.assertOk(ran)
            self.assertEqual(ran.out, "without\n")
            self.assertRegex(ran.err, r"Finished release in [0-9.]+s, isolated\n")
        self.assertOk(self.mud("status", cwd=proj))
        tree = self.mud("tree", cwd=proj)
        self.assertIn("basic-leaf (dev only) (from this machine)\n", tree.out)
        # Its source holds in both: nothing that mud builds may bring a copy of its own.
        (proj / "mud.toml").write_text(manifest('basic-mid = "1.0.0"\nbasic-leaf = { from-machine = true, '
                                                'profiles = ["dev"] }'), "utf-8")
        failed = self.mud("build", "--release", cwd=proj)
        self.assertExit(failed, 2)
        self.assertIn("`basic-mid` needs `basic-leaf`", failed.err)

    def test_remove_and_update(self):
        proj = self.app("basic-leaf = { from-machine = true }", "basic_leaf.hpp")
        refused = self.mud("update", "basic-leaf", cwd=proj)
        self.assertExit(refused, 2)
        self.assertIn("`basic-leaf` comes from this machine", refused.err)
        self.assertOk(self.mud("update", cwd=proj))
        # One that mud built until now, whose entry was rewritten by hand.
        self.assertOk(self.mud("add", "basic-leaf", cwd=proj))
        (proj / "mud.toml").write_text(manifest("basic-leaf = { from-machine = true }"), "utf-8")
        updated = self.mud("update", cwd=proj)
        self.assertOk(updated)
        self.assertIn("Removing basic-leaf from mud.lock: mud.toml has it as one that mud does not build\n",
                      updated.err)
        removed = self.mud("remove", "basic-leaf", cwd=proj)
        self.assertOk(removed)
        self.assertIn("Removing basic-leaf from dependencies\n", removed.err)
        self.assertNotIn("basic-leaf", (proj / "mud.toml").read_text("utf-8"))

    def test_a_mud_library_may_link_the_platform_and_nothing_else_of_the_machine(self):
        name = {"windows": "ws2_32", "macos": "CoreFoundation", "linux": "m"}[SYSTEM]
        library = {"include/tool.hpp": "#pragma once\nint tool_value();\n",
                   "src/tool.cpp": '#include "tool.hpp"\nint tool_value() { return 29; }\n'}
        self.make_project("tool", {
            "mud.toml": manifest(f'os = {{ from-machine = true, libs = ["{name}"] }}', name="tool"),
            **library})
        proj = self.app('tool = { path = "../tool" }', files={
            "src/main.cpp": '#include <tool.hpp>\n#include <cstdio>\n'
                            'int main() { std::printf("%d\\n", tool_value()); }\n'})
        self.runs(proj, 29, ending=", isolated")
        (self.tmp / "tool/mud.toml").write_text(
            manifest("basic-leaf = { from-machine = true }", name="tool"), "utf-8")
        self.fails(proj, "`tool` has `basic-leaf` from the machine", "`mud add basic-leaf`")
        # The project says that it is built: then it is, for the library too.
        self.assertOk(self.mud("add", "basic-leaf", cwd=proj))
        self.runs(proj, 29, ending=", isolated")

    def test_a_library_that_changed_or_went_is_looked_up_again(self):
        proj = self.app("basic-leaf = { from-machine = true }", "basic_leaf.hpp")
        self.runs(proj, 7)
        # As an update by the system's package manager: another folder, and the old one is gone.
        moved = self.tmp / "machine-2"
        self.machine.rename(moved)
        self.machine = moved
        ran = self.runs(proj, 7)
        self.assertIn("Configuring", ran.err)
        shutil.rmtree(moved / "lib/cmake/basic-leaf")
        (moved / "lib" / self.libraries["leaf"].name).unlink()
        self.fails(proj, "this machine has no `basic-leaf`")

    def test_another_version_of_prebuilt_files_with_the_times_of_its_maker(self):
        """Unpacked over the last one, its files may be older than what was built from those."""
        proj = self.app("", files={"src/main.cpp": """\
#include <cstdio>
#include <vendor.hpp>
int main() { std::printf("%d %d\\n", vendor_value(), VENDOR_VERSION); }
"""})
        vendor = proj / "third_party/vendor"
        libs, _ = self.sdk(vendor)
        header = vendor / "inc/vendor.hpp"
        text = header.read_text("utf-8")
        (proj / "mud.toml").write_text(
            manifest(f'[dependencies.vendor]\npath = "third_party/vendor"\n{libs}'), "utf-8")
        for version, day in ((1, 100), (2, 200), (1, 100)):
            header.write_text(f"{text}#define VENDOR_VERSION {version}\n", "utf-8")
            for file in vendor.rglob("*.*"):
                os.utime(file, (day * 86400, day * 86400))
            self.runs(proj, 19, version)
        again = self.runs(proj, 19, 1)
        self.assertNotIn("Configuring", again.err)

    def test_a_header_of_prebuilt_files_that_this_profile_has_not(self):
        proj = self.app("", "vendor.hpp")
        libs, _ = self.sdk(proj / "third_party/vendor")
        (proj / "mud.toml").write_text(manifest(
            f'[dependencies.vendor]\npath = "third_party/vendor"\nprofiles = ["dev"]\n{libs}'), "utf-8")
        self.runs(proj, 19)
        failed = self.mud("build", "--release", cwd=proj)
        self.assertExit(failed, 1)
        self.assertIn("`vendor.hpp` belongs to `vendor`, which mud.toml has in the dev profile only",
                      self.assertErrorFormat(failed, require_help=True)[1])

    def test_in_a_workspace_each_member_links_its_own(self):
        root = self.make_project("ws", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n',
            "one/mud.toml": manifest("basic-leaf = { from-machine = true }", name="one"),
            "one/src/main.cpp": main_of("basic_leaf.hpp"),
            "two/mud.toml": manifest('basic-leaf = { from-machine = true }\n'
                                     'bare = { from-machine = true, libs = ["bare"] }', name="two"),
            "two/src/main.cpp": main_of("basic_leaf.hpp", "bare.hpp"),
        })
        for member, values in (("one", [7]), ("two", [7, 17])):
            ran = self.mud("run", "-p", member, cwd=root)
            self.assertOk(ran)
            self.assertEqual(ran.out.split(), [str(value) for value in values])
        self.assertRegex(ran.err, r"isolated but for 2\n")
        (root / "two/mud.toml").write_text(manifest('basic-leaf = "1.0.0"', name="two"), "utf-8")
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 2)
        self.assertIn("ask for `basic-leaf` in different ways", failed.err)

    # --- build.cmake --------------------------------------------------------------------------

    HATCH = """\
find_package(Kit REQUIRED)
target_link_libraries(bin_app PRIVATE Kit::widget)
"""

    def test_a_lookup_of_build_cmake_is_refused_until_mud_toml_names_it(self):
        proj = self.app("", "widget.hpp", files={"build.cmake": self.HATCH})
        self.fails(proj, "`app` requires the CMake package `Kit`", 'from-machine = ["Kit"]')
        (proj / "mud.toml").write_text(manifest("", '[cmake]\nfrom-machine = ["Kit"]\n'), "utf-8")
        ran = self.runs(proj, 11, ending=", isolated but for 1")
        self.assertIn("Using 1 package from this machine, not isolated: see mud status", ran.err)
        row, _ = self.row(proj, "Kit")
        self.assertIn("not isolated", row)
        # The other lists, each with what it gives back.
        (proj / "build.cmake").write_text(self.HATCH + """\
find_library(BARE bare REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(PIPED REQUIRED IMPORTED_TARGET piped)
if(NOT "$ENV{APP_WORD}" STREQUAL "yes")
  message(FATAL_ERROR "no APP_WORD")
endif()
""", "utf-8")
        (proj / "mud.toml").write_text(manifest("", """\
[cmake]
from-machine = ["Kit"]
variables-from-machine = ["BARE"]
pkg-config-from-machine = ["piped"]
environment = ["APP_WORD"]
"""), "utf-8")
        env = self.env()
        env["APP_WORD"] = "yes"
        self.runs(proj, 11, ending=", isolated but for 3", env=env)

    def test_an_open_project_refuses_build_cmake_nothing(self):
        program = "tool.bat" if WINDOWS else "tool"
        source = self.make_project("fetched", {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                                               "project(fetched CXX)\nadd_library(fetched INTERFACE)\n"
                                               "target_compile_definitions(fetched INTERFACE FETCHED=31)\n"})
        proj = self.app("basic-leaf = \"1.0.0\"", "widget.hpp", rest='[cmake]\nfrom-machine = ["*"]\n', files={
            "build.cmake": self.HATCH + f"""\
find_library(BARE bare REQUIRED)
find_path(BARE_INCLUDE bare.hpp REQUIRED)
find_program(TOOL {program} REQUIRED)
find_package(PkgConfig {"" if WINDOWS or not shutil.which("pkg-config") else "REQUIRED"})
if(PkgConfig_FOUND)
  pkg_check_modules(PIPED REQUIRED IMPORTED_TARGET piped)
endif()
if(NOT "$ENV{{APP_WORD}}" STREQUAL "yes" OR NOT "$ENV{{APP_ROOT}}" STREQUAL "here")
  message(FATAL_ERROR "the environment is not the user's")
endif()
# A program of the machine, by its name.
add_custom_command(OUTPUT "${{CMAKE_BINARY_DIR}}/made.txt"
  COMMAND {program} > "${{CMAKE_BINARY_DIR}}/made.txt" VERBATIM)
add_custom_target(made ALL DEPENDS "${{CMAKE_BINARY_DIR}}/made.txt")
file(DOWNLOAD "{(self.machine / 'include/bare.hpp').as_uri()}" "${{CMAKE_BINARY_DIR}}/got.hpp" STATUS got)
if(NOT got MATCHES "^0;")
  message(FATAL_ERROR "download: ${{got}}")
endif()
include(ExternalProject)
ExternalProject_Add(outer SOURCE_DIR "{source.as_posix()}" INSTALL_COMMAND "")
include(FetchContent)
FetchContent_Declare(fetched SOURCE_DIR "{source.as_posix()}")
FetchContent_MakeAvailable(fetched)
target_link_libraries(bin_app PRIVATE fetched)
install(TARGETS bin_app DESTINATION bin)
"""})
        tools = self.make_project("tools", {program: "@echo made\n" if WINDOWS else "#!/bin/sh\necho made\n"})
        (tools / program).chmod(0o755)
        env = self.env()
        env["PATH"] = str(tools) + os.pathsep + env["PATH"]
        env["APP_WORD"], env["APP_ROOT"] = "yes", "here"
        ran = self.runs(proj, 11, ending=", not isolated", env=env)
        self.assertRegex(ran.err, r"Using \d+ packages from this machine")
        self.assertEqual((proj / ".mud/build/dev/made.txt").read_text("utf-8").strip(), "made")
        self.assertEqual(len(self.entries("basic-leaf")), 1)  # [dependencies] still from the store
        # Its install rules are there for `cmake --install`.
        cmake = env.get("MUD_CMAKE", "cmake")
        subprocess.run([cmake, "--install", str(proj / ".mud/build/dev"), "--prefix",
                        str(self.tmp / "installed")], check=True, capture_output=True)
        self.assertTrue(list((self.tmp / "installed/bin").iterdir()))

    def test_an_open_project_still_links_what_its_entries_say(self):
        proj = self.app('basic-leaf = { from-machine = true }\nbare = { from-machine = true, libs = ["bare"] }\n'
                        'piped = { from-machine = true, pkg-config = ["piped"] }',
                        "basic_leaf.hpp", "bare.hpp", "piped.hpp", rest='[cmake]\nfrom-machine = ["*"]\n')
        ran = self.runs(proj, 7, 17, 13, ending=", not isolated")
        self.assertIn("Using 3 packages from this machine: mud status lists them", ran.err)
        self.row(proj, "piped")
        self.row(proj, "basic-leaf")
        self.row(proj, "bare")

    # --- What this machine really has ----------------------------------------------------------

    # GitHub's Linux machines have it: there a missing one is a failure, not a test left out.
    @unittest.skipUnless(sys.platform == "linux" and (os.environ.get("GITHUB_ACTIONS") or
                                                      Path("/usr/include/zlib.h").exists()),
                         "needs the system's zlib")
    def test_the_zlib_of_a_linux_system(self):
        self.machine = None
        self._registry = None
        proj = self.app("zlib = { from-machine = true }", files={
            "src/main.cpp": '#include <zlib.h>\nint main() { return zlibVersion() == nullptr; }\n'})
        self.runs(proj, ending=", isolated but for 1")
        row, _ = self.row(proj, "zlib")
        self.assertRegex(row, r"this machine: /usr \([0-9.]+\), not isolated +mud add zlib$")


if __name__ == "__main__":
    unittest.main()
