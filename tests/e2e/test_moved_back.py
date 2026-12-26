"""End-to-end tests of what stands in the way when a library is moved from the machine to mud, and
of the way back: wrapped.md, "When a library that was moved does not fit"."""

import os
import subprocess
import unittest

from mudtest import MudTestCase

HEAD = "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C)\n"
GULL_MAIN = '#include "gull_mix.h"\n#include <stdio.h>\nint main(void) { printf("%d\\n", gull_origin()); }\n'
# As a project's own module for SDL2_mixer (julius).
FIND_GULL = """\
find_path(GULL_INCLUDE_DIR gull_mix.h PATH_SUFFIXES include include/BIRDS2)
find_library(GULL_LIBRARY NAMES gull)
set(GULL_LIBRARIES ${GULL_LIBRARY})
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Gull REQUIRED_VARS GULL_LIBRARIES)
"""
# The header where the machine's copy has it, and without a look at whether it is there.
BARE = """\
find_library(GULL_LIBRARY NAMES gull REQUIRED)
get_filename_component(lib "${GULL_LIBRARY}" DIRECTORY)
add_executable(app main.c)
target_include_directories(app PRIVATE "${lib}/../include")
target_link_libraries(app PRIVATE "${GULL_LIBRARY}")
"""
# As SDL3 with libusb: a library built with the project that loads another at run time. The
# optional lookup has nothing to do with it.
IN_TREE = """\
find_path(HAVE_LIBTIT_H libtit_nowhere.h)
find_library(GULL_LIBRARY NAMES gull REQUIRED)
get_filename_component(name "${GULL_LIBRARY}" NAME)
if(NOT name MATCHES "[.](so|dylib|tbd)$")
  message(FATAL_ERROR "\\"${name}\\" is not a .so shared library")
endif()
"""
UNDO = "`mud remove gull` undoes the add"


class MovedBack(MudTestCase):
    def setUp(self):
        super().setUp()
        entries = {}
        for name, find in (("gull", "Gull"), ("heron", "Heron")):
            url, rev = self.lib_repo("mv-" + name)
            entries[name] = {"version": "1.0.0", "git": url, "rev": rev, "find": [find]}
        self.registry(entries)

    def machine(self, kind="STATIC"):
        """The environment of a machine with a gull of its own, which says 7."""
        source = self.make_project("decoy", {
            "CMakeLists.txt": HEAD.replace("app", "decoy") + f"add_library(gull {kind} gull.c)\n"
                              "install(TARGETS gull DESTINATION lib)\n"
                              "install(FILES gull_mix.h DESTINATION include)\n",
            "gull.c": "int gull_origin(void) { return 7; }\n",
            "gull_mix.h": "int gull_origin(void);\n"})
        env = self.env()
        cmake = env.get("MUD_CMAKE", "cmake")
        prefix = self.tmp / "machine"
        for command in (["-S", source, "-B", source / "b", "-G", "Ninja",
                         f"-DCMAKE_INSTALL_PREFIX={prefix}"],
                        ["--build", source / "b"], ["--install", source / "b"]):
            subprocess.run([cmake, *map(str, command)], env=env, check=True, capture_output=True)
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        return env

    def test_a_library_made_against_the_platform_is_no_mixture(self):
        # GLEW links the machine's OpenGL, as it must.
        project = self.make_project("platform", {
            "CMakeLists.txt": HEAD + "find_package(Heron REQUIRED)\nadd_executable(app main.c)\n"
                              "target_link_libraries(app PRIVATE Heron::heron)\n",
            "main.c": "#include <heron.h>\n"
                      "int main(int c, char **v) { (void)v; return heron_root(4.0 * c) != 2.0; }\n"})
        self.assertOk(self.mud("add", "heron", cwd=project))
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertIn("Using nothing from this machine but its platform", ran.err)
        self.assertRunsAgain(project, "")

    def test_a_packages_settings_do_not_reach_the_project(self):
        # mud's own lookup of gull leaves CMAKE_FIND_PACKAGE_PREFER_CONFIG on, as SDL2_mixer's does.
        project = self.make_project("module", {
            "CMakeLists.txt": HEAD + "if(DEFINED CMAKE_FIND_PACKAGE_PREFER_CONFIG)\n"
                              "  message(FATAL_ERROR \"set by nobody here\")\nendif()\n"
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(Gull REQUIRED)\nadd_executable(app main.c)\n"
                              "target_include_directories(app PRIVATE ${GULL_INCLUDE_DIR})\n"
                              "target_link_libraries(app PRIVATE ${GULL_LIBRARY})\n",
            "FindGull.cmake": FIND_GULL, "main.c": GULL_MAIN})
        self.assertOk(self.mud("add", "gull", cwd=project))
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        self.assertRunsAgain(project, "66\n")

    def test_a_build_that_an_add_broke_says_so_and_goes_back(self):
        env = self.machine()
        project = self.make_project("bare", {"CMakeLists.txt": HEAD + BARE, "main.c": GULL_MAIN})
        # Nothing is known of an earlier build.
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        _, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`gull` from mud is the likely cause: " + UNDO, help_line)

        self.assertOk(self.mud("remove", "gull", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "7\n")

        # Now one is, and heron, which that build had, is not suspected.
        self.assertOk(self.mud("add", "heron", cwd=project, env=env))
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        for _ in range(2):  # the second time nothing is configured again
            failed = self.mud("build", cwd=project, env=env)
            self.assertExit(failed, 1)
            _, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertIn("the last build that worked was without `gull`: " + UNDO, help_line)
            self.assertNotIn("heron", help_line)
        self.assertOk(self.mud("remove", "gull", cwd=project, env=env))
        # A mistake of the user's own after that is not laid to any library.
        self.assertOk(self.mud("build", cwd=project, env=env))
        (project / "main.c").write_text("int main(void) { return nothing; }\n", encoding="utf-8")
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        self.assertNotIn("mud remove", failed.err)

    def test_after_mud_init_too(self):
        # `mud init` lists what comes from the machine, and an add takes the library off the list.
        config = ("add_library(Gull::Gull INTERFACE IMPORTED)\nset(Gull_FOUND TRUE)\n"
                  "set(GULL_IS_THE_MACHINES TRUE)\n")
        prefix = self.make_project("installed", {"lib/cmake/Gull/GullConfig.cmake": config})
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        project = self.make_project("listed", {
            "CMakeLists.txt": HEAD + "find_package(Gull REQUIRED)\nif(NOT GULL_IS_THE_MACHINES)\n"
                              '  message(FATAL_ERROR "another gull")\nendif()\n'
                              "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("init", cwd=project, env=env))
        before = (project / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('from-machine = ["Gull"]', before)
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        self.assertIn(UNDO, failed.err)
        removed = self.mud("remove", "gull", cwd=project, env=env)
        self.assertOk(removed)
        self.assertIn("Adding Gull to [cmake] from-machine: this machine answers it again",
                      removed.err)
        self.assertIn('from-machine = ["Gull"]', (project / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=project, env=env))

    @unittest.skipIf(os.name == "nt", "a DLL is linked by its import library there")
    def test_a_library_the_project_needs_shared(self):
        env = self.machine("SHARED")
        project = self.make_project("shared", {"CMakeLists.txt": HEAD + IN_TREE})
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        _, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`gull` cannot come from mud, which builds static libraries, while this "
                      "project needs it as a shared one: " + UNDO, help_line)
        self.assertNotIn("Missing", failed.err)
        self.assertOk(self.mud("remove", "gull", cwd=project, env=env))
        self.assertOk(self.mud("build", cwd=project, env=env))

    def test_an_isolated_build_that_worked_before(self):
        project = self.make_project("isolated", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n',
            "CMakeLists.txt": HEAD + "add_executable(app main.c)\nfind_library(GULL_LIBRARY gull)\n"
                              "if(GULL_LIBRARY)\n  message(FATAL_ERROR \"no good\")\nendif()\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("build", cwd=project))
        self.assertOk(self.mud("add", "gull", cwd=project))
        failed = self.mud("build", cwd=project)
        self.assertExit(failed, 1)
        self.assertIn(UNDO, failed.err)

    @unittest.skipIf(os.name == "nt", "the tools are shell scripts")
    def test_a_meson_that_is_too_old(self):
        def meson(folder, version):
            program = self.tmp / folder / "meson"
            program.parent.mkdir()
            program.write_text(f'#!/bin/sh\nif [ "$1" = --version ]; then echo {version}; exit; fi\n'
                               f"echo this is {version} >&2; exit 3\n", encoding="utf-8")
            program.chmod(0o755)
            return str(program.parent)

        rev = self.lib_commit("mv-heron", {
            "meson.build": "project('heron', 'c',\n  version : '1.0.0',\n"
                           "  # meson_version : '>= 9.0'\n  meson_version : '>= 1.4.0',\n)\n"})
        step = [["meson", "setup"]]
        self.registry({"heron": {
            "version": "1.0.0", "git": (self.tmp / "libs" / "mv-heron").as_uri(), "rev": rev,
            "build": "commands",
            "commands": {"tools": ["meson"], "configure": step, "build": step, "install": step}}})
        project = self.make_project("old", {
            "CMakeLists.txt": HEAD + "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("add", "heron", cwd=project))
        env = self.env()
        env["PATH"] = meson("old-tools", "1.3.2") + os.pathsep + "/usr/bin" + os.pathsep + "/bin"
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`heron` needs `meson` 1.4.0 or newer, and ", message)
        self.assertTrue(message.endswith("/meson is 1.3.2"), msg=message)
        self.assertIn("`mud remove heron` undoes the add", help_line)
        # A newer one is taken from behind it.
        env["PATH"] += os.pathsep + meson("new-tools", "1.4.1")
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        self.assertIn("this is 1.4.1", failed.err)

    def test_a_projects_own_library_is_not_the_machines(self):
        # As fineftp-server: its samples look its library up, and a module of its own answers.
        project = self.make_project("own", {
            "CMakeLists.txt": HEAD + "add_library(own own.c)\n"
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)\n"
                              "find_package(own REQUIRED)\n",
            "cmake/Findown.cmake": "# find_package(own) is answered by this build\n"
                                   "set(own_FOUND TRUE)\n",
            "own.c": "int own(void) { return 0; }\n"})
        built = self.mud("build", cwd=project)
        self.assertOk(built)
        self.assertIn("Using nothing from this machine but its platform", built.err)
        self.assertNotIn("this machine", self.mud("status", cwd=project).out)


if __name__ == "__main__":
    unittest.main()
