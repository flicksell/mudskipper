"""End-to-end tests of what makes a project with its own CMake configured again, and of what a
configure that Ninja runs by itself leaves for mud to say (docs/contracts/wrapped.md, "Configured
again"; docs/contracts/generated-cmake.md, "Regeneration")."""

import http.server
import os
import sys
import threading
import unittest
from pathlib import Path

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

    def test_an_open_build_sees_a_changed_environment(self):
        # What plain CMake does when it is run again: an optional package that is there now is
        # found. The compiler's flags count from the first configure on, as CC does.
        machine = self.machine()
        proj = self.cmake_project(
            "environment",
            "find_package(Gadget QUIET)\n"
            'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "${Gadget_FOUND} ${CMAKE_C_FLAGS}\\n")\n')
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self.seen(proj).split()[0], "0")
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        self.assertEqual(self.seen(proj).split()[0], "1", msg=repr(built))
        self.assertIn("Using 1 package from this machine", built.err, msg=repr(built))
        again = self.mud("build", cwd=proj, env=machine)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        machine["TEMPDIR"] = str(self.tmp / "nix-shell-1")  # which every nix-shell sets anew
        again = self.mud("build", cwd=proj, env=machine)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        machine["CFLAGS"] = "-DFROM_CFLAGS"
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        self.assertIn("-DFROM_CFLAGS", self.seen(proj), msg=repr(built))

    def test_a_changed_path_ends_a_build_with_nothing_to_do(self):
        # CMake looks for packages beside the folders of PATH.
        prefix = Path(self.machine()["CMAKE_PREFIX_PATH"])
        (prefix / "bin").mkdir()
        proj = self.cmake_project("paths", "find_package(Gadget QUIET)\n"
                                  'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "${Gadget_FOUND}\\n")\n')
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self.seen(proj), "0\n")
        env = self.env()
        idle = self.mud("build", cwd=proj, env=env)
        self.assertOk(idle)
        self.assertEqual([line.split()[0] for line in idle.err.splitlines()], ["Finished"], msg=repr(idle))
        env["PATH"] = str(prefix / "bin") + os.pathsep + env["PATH"]
        built = self.mud("build", cwd=proj, env=env)
        self.assertOk(built)
        self.assertTrue(_said(built, "Configuring"), msg=repr(built))
        self.assertEqual(self.seen(proj), "1\n", msg=repr(built))
        self.assertIn("Using 1 package from this machine", built.err, msg=repr(built))

    @unittest.skipIf(os.name == "nt", "scripts stand for the compilers")
    def test_another_compiler_first_on_path_builds_the_project(self):
        proj = self.make_project("plain", {
            "mud.toml": '[package]\nname = "plain"\nversion = "0.1.0"\n',
            "src/main.cpp": '#include <cstdio>\nint main() { std::puts(WHICH); }\n'})
        for name in ("one", "two"):
            for tool, real in (("my-cc", "/usr/bin/cc"), ("my-cxx", "/usr/bin/c++")):
                script = self.tmp / name / tool
                script.parent.mkdir(exist_ok=True)
                script.write_text(f"#!/bin/sh\nexec {real} -DWHICH='\"{name}\"' \"$@\"\n", encoding="utf-8")
                script.chmod(0o755)
        for name, configures in (("one", True), ("one", False), ("two", True), ("two", False), ("one", True)):
            env = self.env()
            env.update(CC="my-cc", CXX="my-cxx", PATH=f"{self.tmp / name}{os.pathsep}{env['PATH']}")
            ran = self.mud("run", cwd=proj, env=env)
            self.assertOk(ran)
            self.assertEqual(ran.out, name + "\n")
            (self.assertIn if configures else self.assertNotIn)("Configuring", ran.err)

    def test_a_package_left_to_the_machine_is_looked_up_in_a_changed_environment(self):
        proj = self.cmake_project(
            "listed", "find_package(Gadget)\n"
                      'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "${Gadget_FOUND}\\n")\n',
            'from-machine = ["Gadget"]\n')
        self.assertOk(self.mud("build", cwd=proj))
        self.assertNotEqual(self.seen(proj), "1\n")
        built = self.mud("build", cwd=proj, env=self.machine())
        self.assertOk(built)
        self.assertEqual(self.seen(proj), "1\n", msg=repr(built))

    def test_a_new_value_of_a_listed_variable_configures_again(self):
        proj = self.cmake_project(
            "catalogs", 'file(WRITE ${CMAKE_BINARY_DIR}/seen.txt "$ENV{XML_CATALOG_FILES}\\n")\n',
            'environment = ["XML_CATALOG_FILES"]\n')
        env = self.env()
        for value in ("/one", "/two"):
            env["XML_CATALOG_FILES"] = value
            built = self.mud("build", cwd=proj, env=env)
            self.assertOk(built)
            self.assertEqual(self.seen(proj), value + "\n", msg=repr(built))
        again = self.mud("build", cwd=proj, env=env)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))


class NinjaConfigures(ReconfigureCase):
    """An edit of a CMakeLists.txt below the top one is noticed by Ninja, which configures."""

    def test_a_lookup_added_in_a_subdirectory_gets_the_help(self):
        url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry({"basic-find": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev,
                                      "find": ["custompkg"]}})
        proj = self.cmake_project("below", "add_subdirectory(src)\n", "", {"src/CMakeLists.txt": ""})
        self.assertOk(self.mud("build", cwd=proj))
        (proj / "src" / "CMakeLists.txt").write_text("find_package(custompkg REQUIRED)\n",
                                                     encoding="utf-8")
        for _ in range(2):
            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            message, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertIn("requires the CMake package `custompkg`", message, msg=repr(failed))
            self.assertIn("mud add basic-find", help_line, msg=repr(failed))
        self.assertOk(self.mud("add", "basic-find", cwd=proj))
        self.assertOk(self.mud("build", cwd=proj))

    def test_a_mistake_in_a_built_project_leaves_its_libraries_in_the_store(self):
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.make_project("mistake", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(mistake CXX)\n"
                              "include(FetchContent)\n"
                              f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)\n"
                              "FetchContent_MakeAvailable(mybase)\nadd_subdirectory(src)\n",
            "src/CMakeLists.txt": "add_executable(app main.cpp)\n"
                                  "target_link_libraries(app PRIVATE ix-base)\n",
            "src/main.cpp": '#include "ix_base.hpp"\nint main() { return ix_base_value() - 101; }\n'})
        self.assertOk(self.mud("run", cwd=proj))
        below = proj / "src" / "CMakeLists.txt"
        right = below.read_text(encoding="utf-8")
        below.write_text(right + "no_such_command()\n", encoding="utf-8")
        for _ in range(2):
            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            self.assertIn("no_such_command", failed.err, msg=repr(failed))
            self.assertNotIn("Using FetchContent", failed.err, msg=repr(failed))
        below.write_text(right, encoding="utf-8")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))

    def test_an_error_of_ninjas_configure_is_shown_once(self):
        # Also with a CMake that has something to say of an option mud gives it, as newer ones have.
        env = self.env()
        if os.name != "nt":
            cmake = self.make_project("tools", {
                "cmake": "#!/bin/sh\ncase \"$*\" in *--no-warn-unused-cli*)\n"
                         "  echo 'The --no-warn-unused-cli option is deprecated.' >&2;;\nesac\n"
                         f'exec "{env["MUD_CMAKE"]}" "$@"\n'}) / "cmake"
            cmake.chmod(0o755)
            env["MUD_CMAKE"] = str(cmake)
        for name, extra in (("open", None), ("isolated", "")):
            with self.subTest(name):
                proj = self.cmake_project(name, "add_subdirectory(src)\n", extra,
                                          {"src/CMakeLists.txt": ""})
                self.assertOk(self.mud("build", cwd=proj, env=env))
                below = proj / "src" / "CMakeLists.txt"
                for flags in ((), ("-v",)):
                    below.write_text(f'message(STATUS "{len(flags)}")\n'
                                     'message(FATAL_ERROR "no such luck")\n', encoding="utf-8")
                    # The first is Ninja's, the second one of mud's own alone.
                    for _ in range(2):
                        failed = self.mud("build", *flags, cwd=proj, env=env)
                        self.assertExit(failed, 1)
                        self.assertEqual((failed.out + failed.err).count("no such luck"), 1,
                                         msg=repr(failed))
                        self.assertErrorFormat(failed)
                    below.write_text("", encoding="utf-8")
                    self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_what_ninjas_configure_found_is_counted_and_listed(self):
        machine = self.machine()
        proj = self.cmake_project("counted", "add_subdirectory(src)\n", None,
                                  {"src/CMakeLists.txt": ""})
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        self.assertIn("Using no library from this machine", built.err, msg=repr(built))
        (proj / "src" / "CMakeLists.txt").write_text(
            "find_package(Gadget REQUIRED)\nfind_path(GG_INCLUDE_DIR gadget.h)\n",
            encoding="utf-8")
        built = self.mud("build", cwd=proj, env=machine)
        self.assertOk(built)
        said = [line.split(":")[0] for line in _said(built, "Using")]
        # Once for that configure, as for one of mud's.
        again = self.mud("build", cwd=proj, env=machine)
        self.assertOk(again)
        self.assertEqual(_said(again, "Using"), [], msg=repr(again))
        self.mud("clean", cwd=proj)
        fresh = self.mud("build", cwd=proj, env=machine)
        self.assertOk(fresh)
        self.assertEqual(said, [line.split(":")[0] for line in _said(fresh, "Using")],
                         msg=repr(built))
        self.assertIn("from this machine", said[0], msg=repr(built))

    def test_what_ninjas_configure_found_is_in_the_status(self):
        if self.cmake_version() < (4, 1):
            self.skipTest("an older CMake does not log its find commands")
        machine = self.machine()
        proj = self.cmake_project("status", "add_subdirectory(src)\n", None,
                                  {"src/CMakeLists.txt": ""})
        self.assertOk(self.mud("build", cwd=proj, env=machine))
        (proj / "src" / "CMakeLists.txt").write_text("find_path(GG_INCLUDE_DIR gadget.h)\n",
                                                     encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj, env=machine))
        status = self.mud("status", cwd=proj, env=machine)
        self.assertOk(status)
        self.assertIn("GG_INCLUDE_DIR", status.out, msg=repr(status))

    def test_a_download_ninjas_configure_made_is_counted(self):
        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                self.send_response(200)
                self.send_header("Content-Length", "0")
                self.end_headers()

            def log_message(self, format, *args):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        env = self.env()
        env["NO_PROXY"] = env["no_proxy"] = "127.0.0.1"
        proj = self.cmake_project("downloads", "add_subdirectory(src)\n", None,
                                  {"src/CMakeLists.txt": ""})
        self.assertOk(self.mud("build", cwd=proj, env=env))
        below = proj / "src" / "CMakeLists.txt"
        said = "1 file its configure downloads, with no hash"
        for text, there in (
            (f"file(DOWNLOAD http://127.0.0.1:{server.server_address[1]}/answer.cmake "
             "${CMAKE_BINARY_DIR}/answer.cmake)\n", True),
            ("", False),
        ):
            below.write_text(text, encoding="utf-8")
            built = self.mud("build", cwd=proj, env=env)
            self.assertOk(built)
            self.assertEqual(said in built.err, there, msg=repr(built))
            again = self.mud("build", cwd=proj, env=env)
            self.assertOk(again)
            self.assertNotIn("Configuring", again.err, msg=repr(again))
            # Said once for each configure; the status always has it.
            self.assertNotIn(said, again.err, msg=repr(again))
            status = self.mud("status", cwd=proj, env=env)
            self.assertOk(status)
            self.assertEqual("answer.cmake" in status.out, there, msg=repr(status))
