"""End-to-end tests of what makes a project with its own CMake configured again, and of what a
configure that Ninja runs by itself leaves for mud to say (docs/contracts/wrapped.md, "Configured
again"; docs/contracts/generated-cmake.md, "Regeneration")."""

import sys

from mudtest import MudTestCase

GADGET = """\
include_guard()
add_library(Gadget::Gadget INTERFACE IMPORTED)
set_target_properties(Gadget::Gadget PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/../../../include")
"""

HEAD = "cmake_minimum_required(VERSION 3.20)\nproject({} C)\n"
APP = "add_executable(app main.c)\n"
MAIN = "int main(void) { return 0; }\n"


def _said(completed, verb):
    return [line.strip() for line in completed.err.splitlines() if line.strip().startswith(verb)]


class ReconfigureCase(MudTestCase):
    def machine(self):
        """The environment of a machine that has Gadget: a CMake package, a header and a
        pkg-config module of its own."""
        prefix = self.make_project(
            "machine",
            {
                "lib/cmake/Gadget/GadgetConfig.cmake": GADGET,
                "include/gadget.h": "#define GADGET 7\n",
                "lib/pkgconfig/gizmo.pc": "Name: gizmo\nDescription: gizmo\nVersion: 1.5\n",
            },
        )
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        env["PKG_CONFIG_PATH"] = str(prefix / "lib" / "pkgconfig")
        return env

    def cmake_project(self, name, cmake, manifest=None, files=None):
        """A C project whose CMake writes what it saw to <build>/seen.txt."""
        files = {"CMakeLists.txt": HEAD.format(name) + cmake + APP, "main.c": MAIN, **(files or {})}
        if manifest is not None:
            files["mud.toml"] = (f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                                 f'[cmake]\nroot = "CMakeLists.txt"\n{manifest}')
        return self.make_project(name, files)

    def seen(self, proj):
        return (proj / ".mud" / "build" / "dev" / "seen.txt").read_text(encoding="utf-8")

    def lists(self, proj, lines):
        """Gives the project's mud.toml `lines` as all that follows `root` under [cmake]."""
        path = proj / "mud.toml"
        head = path.read_text(encoding="utf-8").partition('root = "CMakeLists.txt"\n')
        path.write_text(head[0] + head[1] + lines, encoding="utf-8")


class Reconfigure(ReconfigureCase):
    def isolated_again(self, name, entry, cmake, files=None):
        """Builds with `entry` in mud.toml, where the machine's copy is found, then without: the
        machine's copy must be gone, as in a fresh folder."""
        machine = self.machine()
        proj = self.cmake_project(name, cmake, entry + "\n", files)
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        self.assertIn("isolated but for 1", built.err, msg=repr(built))
        self.assertEqual(self.seen(proj), "found\n", msg=repr(built))
        self.lists(proj, "")
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        self.assertTrue(_said(built, "Finished")[0].endswith(", isolated"), msg=repr(built))
        self.assertEqual(self.seen(proj), "missing\n", msg=repr(built))

    def test_a_variable_taken_off_the_machines_list_is_looked_up_again(self):
        self.isolated_again(
            "variable", 'variables-from-machine = ["GADGET_INCLUDE_DIR"]',
            "find_path(GADGET_INCLUDE_DIR gadget.h)\n"
            'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "missing\\n")\n'
            "if(GADGET_INCLUDE_DIR)\n"
            '  file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "found\\n")\nendif()\n')

    def test_a_package_taken_off_the_machines_list_is_looked_up_again(self):
        self.isolated_again(
            "package", 'from-machine = ["Gadget"]',
            "list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)\n"
            "find_package(Gadget)\n"
            'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "missing\\n")\n'
            "if(Gadget_FOUND)\n"
            '  file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "found\\n")\nendif()\n',
            {"cmake/FindGadget.cmake":
                "find_path(GADGET_DIR_OF gadget.h)\n"
                "include(FindPackageHandleStandardArgs)\n"
                "find_package_handle_standard_args(Gadget REQUIRED_VARS GADGET_DIR_OF)\n"})

    def test_a_module_taken_off_the_machines_list_is_looked_up_again(self):
        if sys.platform == "win32":
            self.skipTest("the machine's pkg-config is not looked up by a fixture there")
        self.isolated_again(
            "module", 'pkg-config-from-machine = ["gizmo"]',
            "find_package(PkgConfig REQUIRED)\npkg_check_modules(GIZMO gizmo)\n"
            'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "missing\\n")\n'
            "if(GIZMO_FOUND)\n"
            '  file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "found\\n")\nendif()\n')
