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
        self.known = entries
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
        self.assertIn("Using no library from this machine", ran.err)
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

    def machine_of(self, packages):
        """The environment of a machine with these CMake packages: name -> its config file."""
        prefix = self.make_project("packages", {
            f"lib/cmake/{name}/{name}Config.cmake": text for name, text in packages.items()})
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        return env

    def split_index(self):
        """An index with Split in two packages, as Qt is, and with gull and heron."""
        entries = {}
        for name, find in (("split-base", ["Split", "Splitcore", "Splitgui"]),
                           ("split-part", ["Splitpart"])):
            url, rev = self.lib_repo(name)
            entries[name] = {"version": "1.0.0", "git": url, "rev": rev, "find": find}
        entries["split-base"]["targets"] = ["Split::gui"]
        self.registry(entries)

    def test_the_parts_a_project_asks_for_come_along(self):
        # apkstudio asks Qt6 for Svg, which is a package of its own.
        self.split_index()
        env = self.machine_of({"Split": "set(Split_FOUND TRUE)\nset(SPLIT_IS_THE_MACHINES 1)\n"})
        project = self.make_project("parts", {
            "CMakeLists.txt": HEAD.replace("LANGUAGES C", "LANGUAGES CXX")
                              + "find_package(Split REQUIRED COMPONENTS core part)\n"
                              "if(SPLIT_IS_THE_MACHINES)\n  file(WRITE ${CMAKE_BINARY_DIR}/m.cpp "
                              "\"int main() {}\")\n  add_executable(app ${CMAKE_BINARY_DIR}/m.cpp)\n"
                              "else()\n  add_executable(app main.cpp)\n"
                              "  target_link_libraries(app PRIVATE Split::part)\nendif()\n",
            "main.cpp": '#include <cstdio>\n#include "split_part.hpp"\n'
                        'int main() { std::printf("%d\\n", split_part_value()); }\n'})
        self.assertOk(self.mud("build", cwd=project, env=env))
        added = self.mud("add", "split-base", cwd=project, env=env)
        self.assertOk(added)
        self.assertIn("Adding split-part 1.0.0 to dependencies: the project asks `Split` for `part`",
                      added.err)
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "142\n")
        # The way back is one command, which removes both.
        removed = self.mud("remove", "split-base", cwd=project, env=env)
        self.assertOk(removed)
        self.assertIn("Removing split-part from dependencies: it was added with split-base",
                      removed.err)
        self.assertNotIn("split", (project / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=project, env=env))
        # A part that was removed by itself is not looked for again.
        self.assertOk(self.mud("add", "split-base", cwd=project, env=env))
        self.assertOk(self.mud("remove", "split-part", cwd=project, env=env))
        self.assertOk(self.mud("remove", "split-base", cwd=project, env=env))

    def test_a_package_made_for_the_machines_copy_comes_along(self):
        # fheroes2: SDL2_mixer's CMake package wants all it is linked with to agree on SDL2_SHARED.
        self.split_index()
        machine = {
            "Split": "set(Split_FOUND TRUE)\n",
            "Splitpart": "set(Splitpart_FOUND TRUE)\nadd_library(Splitpart::p INTERFACE IMPORTED)\n"
                         "set_target_properties(Splitpart::p PROPERTIES INTERFACE_Split_SHARED 1)\n",
            # Nothing of it is made for Split.
            "Splitcore": "set(Splitcore_FOUND TRUE)\n"}
        env = self.machine_of(machine)
        project = self.make_project("together", {
            "CMakeLists.txt": HEAD + "find_package(Split REQUIRED)\nfind_package(Splitpart REQUIRED)\n"
                              "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("build", cwd=project, env=env))
        added = self.mud("add", "split-base", cwd=project, env=env)
        self.assertOk(added)
        self.assertIn("Adding split-part 1.0.0 to dependencies: this machine's `Splitpart` is made "
                      "for its own `Split`", added.err)

    def test_a_version_the_index_does_not_have(self):
        # SimpleNES asks for SFML 2, and the index has 3. heron still moves.
        env = self.machine_of({"Gull": "set(Gull_FOUND TRUE)\n",
                               "Heron": "set(Heron_FOUND TRUE)\n"})
        version = self.tmp / "packages" / "lib" / "cmake" / "Gull" / "GullConfigVersion.cmake"
        version.write_text("set(PACKAGE_VERSION 0.4)\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n",
                           encoding="utf-8")
        files = {
            "CMakeLists.txt": HEAD + "find_package(Heron REQUIRED)\nfind_package(Gull 0.4 REQUIRED)\n"
                              "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n"}
        self.lib_commit("mv-gull", {"GullConfigVersion.cmake":
                                    "set(PACKAGE_VERSION 1.0.0)\nif(PACKAGE_FIND_VERSION_MAJOR EQUAL 1)\n"
                                    "  set(PACKAGE_VERSION_COMPATIBLE TRUE)\nendif()\n"})
        text = (self.tmp / "libs" / "mv-gull" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.known["gull"]["rev"] = self.lib_commit("mv-gull", {"CMakeLists.txt": text +
                              "install(FILES GullConfigVersion.cmake DESTINATION lib/cmake/Gull)\n"})
        self.registry(self.known)
        project = self.make_project("older", files)
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "heron", "gull", cwd=project, env=env))
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("requires `Gull` version 0.4", message)
        self.assertIn("the index has no version 0 of `gull`: it can stay on this machine, and other "
                      "libraries still move to mud", help_line)
        self.assertIn(UNDO, help_line)
        self.assertOk(self.mud("remove", "gull", cwd=project, env=env))
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertRegex(self.mud("status", cwd=project, env=env).out, r"(?m)^heron +mud store")

    def test_a_version_the_index_does_not_have_is_known_at_the_add(self):
        # SimpleNES built SFML 3 and all it needs for nine minutes before it heard. The machine's
        # package says that it takes its own major version only, as SFML's does.
        env = self.machine_of({"Gull": "set(Gull_FOUND TRUE)\n",
                               "Heron": "set(Heron_FOUND TRUE)\n"})
        folder = self.tmp / "packages" / "lib" / "cmake"
        strict = ("set(PACKAGE_VERSION 0.4)\nif(PACKAGE_FIND_VERSION_MAJOR STREQUAL \"0\")\n"
                  "  set(PACKAGE_VERSION_COMPATIBLE TRUE)\nendif()\n")
        (folder / "Gull" / "GullConfigVersion.cmake").write_text(strict, encoding="utf-8")
        (folder / "Heron" / "HeronConfigVersion.cmake").write_text(
            "set(PACKAGE_VERSION 0.4)\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n", encoding="utf-8")
        project = self.make_project("early", {
            "CMakeLists.txt": HEAD + "find_package(Heron 0.4 REQUIRED)\nfind_package(Gull 0.4 REQUIRED)\n"
                              "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("build", cwd=project, env=env))
        refused = self.mud("add", "heron", "gull", cwd=project, env=env)
        self.assertExit(refused, 1)
        message, help_line = self.assertErrorFormat(refused, require_help=True)
        self.assertEqual(message, "error: the project asks CMake for `Gull` 0.4, and the index has no "
                                  "version 0 of `gull`")
        self.assertEqual(help_line.strip(), "help: it can stay on this machine, and other libraries still move to "
                                    "mud; `mud add gull@1.0.0` adds 1.0.0 all the same")
        self.assertFalse((project / "mud.toml").exists())
        # One that may take a newer one is for the build to say; and what the user insists on.
        self.assertOk(self.mud("add", "heron", cwd=project, env=env))
        self.assertOk(self.mud("add", "gull@1.0.0", cwd=project, env=env))

    def test_a_library_of_the_machine_made_for_its_copy_of_a_moved_one(self):
        # nemo-speech: this machine's protobuf calls functions of this machine's abseil.
        env = self.machine_of({
            "Gull": "add_library(Gull::gull INTERFACE IMPORTED)\nset(Gull_FOUND TRUE)\n",
            "Heron": "add_library(Heron::heron INTERFACE IMPORTED)\nset_target_properties(Heron::heron "
                     "PROPERTIES INTERFACE_LINK_LIBRARIES Gull::gull)\nset(Heron_FOUND TRUE)\n"})
        project = self.make_project("made-for", {
            "CMakeLists.txt": HEAD + "find_package(Gull REQUIRED)\nfind_package(Heron REQUIRED)\n"
                              "add_executable(app main.c)\ntarget_link_libraries(app PRIVATE Heron::heron)\n",
            "main.c": "int main(void) { return 0; }\n"})
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        (project / "main.c").write_text("int heron_of_another_gull(void);\n"
                                        "int main(void) { return heron_of_another_gull(); }\n",
                                        encoding="utf-8")
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        _, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`Heron` of this machine was made for this machine's `gull`, and may not go with "
                      "mud's: mud add heron; ", help_line)
        self.assertIn(UNDO, help_line)

    def test_a_version_that_the_projects_own_module_judges(self):
        # As SimpleNES, which brings a FindSFML.cmake: mud cannot know what it takes.
        env = self.machine()
        project = self.make_project("doubt", {
            "CMakeLists.txt": HEAD + "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(Gull 0.4 REQUIRED)\nadd_executable(app main.c)\n"
                              "target_include_directories(app PRIVATE ${GULL_INCLUDE_DIR})\n"
                              "target_link_libraries(app PRIVATE ${GULL_LIBRARIES})\n",
            "FindGull.cmake": FIND_GULL, "main.c": GULL_MAIN})
        self.assertOk(self.mud("build", cwd=project, env=env))
        added = self.mud("add", "gull", cwd=project, env=env)
        self.assertOk(added)
        self.assertIn("warning: the project asks CMake for `Gull` 0.4, and mud has gull 1.0.0: whether "
                      "its own FindGull.cmake takes that shows only when all is built; `mud remove gull` "
                      "undoes the add", added.err)
        self.assertOk(self.mud("build", cwd=project, env=env))

    @unittest.skipIf(os.name == "nt", "a DLL is linked by its import library there")
    def test_a_library_the_project_needs_shared(self):
        env = self.machine("SHARED")
        project = self.make_project("shared", {
            "CMakeLists.txt": HEAD + IN_TREE + "find_package(Heron)\n"})
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertOk(self.mud("add", "heron", "gull", cwd=project, env=env))
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        _, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("this project needs `gull` as a shared library: set `options = "
                      "{ BUILD_SHARED_LIBS = true }` on it in mud.toml, or " + UNDO, help_line)
        self.assertNotIn("Missing", failed.err)
        # That one stays on the machine, and the other one stays moved.
        self.assertOk(self.mud("remove", "gull", cwd=project, env=env))
        self.assertOk(self.mud("build", cwd=project, env=env))
        self.assertRegex(self.mud("status", cwd=project, env=env).out, r"(?m)^heron +mud store")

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
        # The index's is used where it has one, which installs a program and no library.
        tool = self.make_project("tool", {"meson": '#!/bin/sh\nif [ "$1" = --version ]; then echo '
                                          "1.5.0; exit; fi\necho this is of the index >&2; exit 3\n"})
        run = [["sh", "-c", "mkdir -p {destdir}{prefix}/bin && cp {source}/meson {destdir}{prefix}/bin "
                            "&& chmod +x {destdir}{prefix}/bin/meson"]]
        self._git(tool, "init", "-q", "-b", "main")
        self._git(tool, "add", "-A")
        self._git(tool, "commit", "-q", "-m", "tool")
        entries = {"heron": {
            "version": "1.0.0", "git": (self.tmp / "libs" / "mv-heron").as_uri(), "rev": rev,
            "build": "commands",
            "commands": {"tools": ["meson"], "configure": step, "build": step, "install": step}}}
        for version, used in (("1.3.9", False), ("1.5.0", True)):
            self.registry(dict(entries, meson={
                "version": version, "git": tool.as_uri(), "rev": self._git(tool, "rev-parse", "HEAD").strip(),
                "build": "commands",
                "commands": {"tools": ["sh"], "build": [["sh", "-c", "true"]], "install": run}}))
            failed = self.mud("build", cwd=project, env=env)
            self.assertExit(failed, 1)
            said = "Using meson 1.5.0 from the index, which building `heron` needs: "
            (self.assertIn if used else self.assertNotIn)(said, failed.err)
            (self.assertIn if used else self.assertNotIn)("this is of the index", failed.err)
        self.registry(entries)
        # A newer one is taken from behind it.
        env["PATH"] += os.pathsep + meson("new-tools", "1.4.1")
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        self.assertIn("this is 1.4.1", failed.err)

    @unittest.skipIf(os.name == "nt", "the tools are shell scripts")
    def test_a_tool_of_the_index_that_this_machine_cannot_use(self):
        """It is as if the index had none: what is said is about the machine's own, and why not this."""
        def script(path, text):
            path.parent.mkdir(exist_ok=True)
            path.write_text(text, encoding="utf-8")
            path.chmod(0o755)

        script(self.tmp / "old" / "meson", "#!/bin/sh\necho 1.3.2\n")
        interpreter = self.tmp / "python" / "python3"
        interpreter.parent.mkdir()
        interpreter.symlink_to("/bin/sh")
        works = 'if [ "$1" = --version ]; then echo 1.5.0; exit; fi\necho this is of the index >&2; exit 3\n'
        tool = self.make_project("tools", {
            "old-python": "#!/bin/sh\n\necho 'Works only with python 3.10+.'\necho 'You have 3.9'\nexit 1\n",
            "python": f"#!{interpreter}\n{works}", "older": "#!/bin/sh\necho 1.3.9\n"})
        self._git(tool, "init", "-q", "-b", "main")
        self._git(tool, "add", "-A")
        self._git(tool, "commit", "-q", "-m", "tools")
        rev = self.lib_commit("mv-heron", {
            "meson.build": "project('ibis', 'c', meson_version : '>= 1.4.0')\n"})

        libraries = {name: {**self.known[of], "find": [], "build": "commands", "commands": {
            "tools": [needs], "build": [[needs, "setup"]], "install": [[needs, "install"]]}}
            for name, of, needs in (("ibis", "heron", "meson"), ("kiwi", "gull", "grinder"))}
        libraries["ibis"]["rev"] = rev

        def index(name, program, build="true"):
            """The two libraries, one that needs Meson 1.4.0 and one any grinder, and one of these."""
            place = "{destdir}{prefix}/bin"
            self.registry({**libraries, name: {
                "version": "1.5.0", "git": tool.as_uri(), "rev": self._git(tool, "rev-parse", "HEAD").strip(),
                "build": "commands", "commands": {
                    "tools": ["sh"], "build": [["sh", "-c", build]],
                    "install": [["sh", "-c", f"mkdir -p {place} && cp {{source}}/{program} {place}/{name} && "
                                             f"chmod +x {place}/{name}"]]}}})

        env = self.env()
        env["PATH"] = os.pathsep.join([str(self.tmp / "old"), "/usr/bin", "/bin"])
        projects = {}

        def says(library, message, unusable):
            if library not in projects:
                projects[library] = self.make_project(f"of-{library}", {
                    "CMakeLists.txt": HEAD + "add_executable(app main.c)\n",
                    "main.c": "int main(void) { return 0; }\n"})
                self.assertOk(self.mud("add", library, cwd=projects[library]))
            failed = self.mud("build", cwd=projects[library], env=env)
            self.assertExit(failed, 1)
            said, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertRegex(said, message + "; the index's `.*` cannot be used here: " + unusable + "$")
            self.assertRegex(help_line, "(?i)install")

        machine = "`ibis` needs `meson` 1.4.0 or newer, and .*/meson is 1.3.2"
        index("meson", "python", build="exit 1")
        says("ibis", machine, "building `meson` failed: `sh -c .*` exited with 1")
        index("meson", "old-python")
        says("ibis", machine, r"Works only with python 3\.10\+")
        index("meson", "older")
        says("ibis", machine, "it is 1.3.9")
        index("grinder", "old-python")
        says("kiwi", "`kiwi` needs `grinder`, which is not installed", r"Works only with python 3\.10\+")
        # One that worked, until the program that runs it was removed.
        index("meson", "python")
        failed = self.mud("build", cwd=projects["ibis"], env=env)
        self.assertExit(failed, 1)
        self.assertIn("this is of the index", failed.err)
        interpreter.unlink()
        says("ibis", machine, ".*(python3|No such file).*")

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
        self.assertIn("Using no library from this machine", built.err)
        self.assertNotIn("this machine", self.mud("status", cwd=project).out)


if __name__ == "__main__":
    unittest.main()
