"""End-to-end tests of the build of a CMake project with no mud.toml: what plain CMake builds on
this machine, `mud build` builds, and says what is not isolated. docs/contracts/wrapped.md, "Open
and isolated builds"."""

import http.server
import shutil
import sys
import threading

from mudtest import MudTestCase

# The packages "the machine" has: each is a header whose function returns 7.
CONFIG = """\
add_library({name}::{name} INTERFACE IMPORTED)
set_target_properties({name}::{name} PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${{CMAKE_CURRENT_LIST_DIR}}/../../../include")
set({name}_FOUND TRUE)
"""

TWO = """\
cmake_minimum_required(VERSION 3.20)
project(reader CXX)
find_package(custompkg REQUIRED)
find_package(otherpkg REQUIRED)
add_executable(reader main.cpp)
target_link_libraries(reader PRIVATE custompkg::custompkg otherpkg::otherpkg)
"""

TWO_MAIN = """\
#include <basic_find.hpp>
#include <other.hpp>
#include <cstdio>
int main() { std::printf("value=%d other=%d\\n", basic_find_value(), other_value()); }
"""

BASE_MAIN = """\
#include <cstdio>
#include "ix_base.hpp"
int main() { std::printf("base=%d\\n", ix_base_value()); }
"""


def _said(completed, verb):
    return [line.strip() for line in completed.err.splitlines() if line.strip().startswith(verb)]


class OpenBuild(MudTestCase):
    def machine(self):
        """The environment of a machine that has custompkg and otherpkg installed."""
        inline = "#pragma once\ninline int {}() {{ return 7; }}\n"
        prefix = self.make_project(
            "machine",
            {
                "lib/cmake/custompkg/custompkg-config.cmake": CONFIG.format(name="custompkg"),
                "lib/cmake/otherpkg/otherpkg-config.cmake": CONFIG.format(name="otherpkg"),
                "include/basic_find.hpp": inline.format("basic_find_value"),
                "include/other.hpp": inline.format("other_value"),
            },
        )
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        return env

    def index(self):
        url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry({"basic-find": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev,
                                      "find": ["custompkg"]}})

    def test_the_machines_packages_are_used_and_counted_and_nothing_is_written(self):
        self.index()
        machine = self.machine()
        proj = self.make_project("reader", {"CMakeLists.txt": TWO, "main.cpp": TWO_MAIN})
        before = self.project_entries(proj)
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7 other=7\n", msg=repr(ran))
        self.assertEqual(len(_said(ran, "Configuring")), 1, msg=repr(ran))
        self.assertEqual(
            _said(ran, "Using"),
            ["Using 2 packages from this machine: mud status lists them, mud init records them"],
            msg=repr(ran),
        )
        self.assertTrue(_said(ran, "Finished")[0].endswith(", not isolated"), msg=repr(ran))
        self.assertEqual(self.project_entries(proj), before)
        self.assertEqual((proj / ".mud" / ".gitignore").read_text(encoding="utf-8").strip(), "*")

        status = self.mud("status", cwd=proj, env=machine)
        self.assertOk(status)
        rows = {line.split()[0]: line for line in status.out.splitlines()[1:]}
        self.assertEqual(set(rows), {"custompkg", "otherpkg"}, msg=repr(status))
        self.assertIn("mud add basic-find", rows["custompkg"])
        self.assertIn("not in the index", rows["otherpkg"])

    def test_adding_libraries_one_at_a_time_keeps_the_project_building(self):
        self.index()
        machine = self.machine()
        proj = self.make_project("reader", {"CMakeLists.txt": TWO, "main.cpp": TWO_MAIN})
        self.assertOk(self.mud("build", cwd=proj, env=machine))

        self.assertOk(self.mud("add", "basic-find", cwd=proj, env=machine))
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('from-machine = ["*"]', text)
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=66 other=7\n", msg=repr(ran))
        self.assertEqual(_said(ran, "Using"),
                         ["Using 1 package from this machine: mud status lists it"], msg=repr(ran))

        other = self.make_project(
            "libs/otherlib",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\nproject(otherpkg CXX)\n"
                    "add_library(otherpkg STATIC other.cpp)\n"
                    "add_library(otherpkg::otherpkg ALIAS otherpkg)\n"
                    "target_include_directories(otherpkg PUBLIC $<BUILD_INTERFACE:"
                    "${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include>)\n"
                    "install(TARGETS otherpkg EXPORT otherpkg DESTINATION lib)\n"
                    "install(FILES other.hpp DESTINATION include)\n"
                    "install(EXPORT otherpkg NAMESPACE otherpkg:: FILE otherpkg-config.cmake"
                    " DESTINATION lib/cmake/otherpkg)\n"
                ),
                "other.hpp": "#pragma once\nint other_value();\n",
                "other.cpp": '#include "other.hpp"\nint other_value() { return 8; }\n',
            },
        )
        self.assertOk(self.mud("add", "otherpkg", "--path", str(other), cwd=proj, env=machine))
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=66 other=8\n", msg=repr(ran))
        self.assertEqual(_said(ran, "Using"),
                         ['Using no library from this machine: to keep it so, delete '
                          '`from-machine = ["*"]` from mud.toml'], msg=repr(ran))
        for res in (ran, self.mud("build", cwd=proj, env=machine)):
            self.assertTrue(_said(res, "Finished")[0].endswith("s, no library from this machine"),
                            msg=repr(res))

        # Nothing is left to leave to the machine: the line can go, and the build is isolated.
        (proj / "mud.toml").write_text(
            (proj / "mud.toml").read_text(encoding="utf-8").replace('from-machine = ["*"]\n', ""),
            encoding="utf-8")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=66 other=8\n", msg=repr(ran))
        self.assertTrue(_said(ran, "Finished")[0].endswith(", isolated"), msg=repr(ran))

    def test_init_isolated_is_the_strict_build(self):
        self.index()
        machine = self.machine()
        proj = self.make_project("reader", {"CMakeLists.txt": TWO, "main.cpp": TWO_MAIN})
        self.assertOk(self.mud("init", "--isolated", "--no-agents", cwd=proj, env=machine))
        self.assertNotIn("from-machine", (proj / "mud.toml").read_text(encoding="utf-8"))
        failed = self.mud("build", cwd=proj, env=machine)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("requires the CMake package `custompkg`", message, msg=repr(failed))
        self.assertIn("mud add basic-find", help_line, msg=repr(failed))

        both = self.make_project("both", {"CMakeLists.txt": TWO})
        refused = self.mud("init", "--isolated", "--lib", cwd=both)
        self.assertExit(refused, 2)
        self.assertFalse((both / "mud.toml").exists())

    def test_a_required_package_the_machine_lacks_is_the_error(self):
        self.index()
        proj = self.make_project("reader", {"CMakeLists.txt": TWO, "main.cpp": TWO_MAIN})
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertEqual(message, "error: `reader` requires the CMake package `custompkg`, which "
                                  "CMake does not find on this machine", msg=repr(failed))
        self.assertIn("mud add basic-find", help_line, msg=repr(failed))
        self.assertFalse((proj / "mud.toml").exists())

    def test_a_project_that_says_its_top_folder_is_another(self):
        # As i2pd: its CMakeLists.txt is in build/, and it means the folder above from its first
        # lines on, where its own modules are.
        url, rev = self.lib_repo("ix-base")
        self.registry({"ix-base": {"version": "1.2.0", "git": url, "rev": rev, "find": ["IxBase"]}})
        manifest = (
            '[package]\nname = "moved"\nversion = "0.1.0"\n\n[cmake]\n'
            'root = "build/CMakeLists.txt"\n{open}\n[dependencies]\n'
            'ix-base = {{ version = "1.2.0", aliases = {{ base = "IxBase::ix-base" }} }}\n'
        )
        proj = self.make_project(
            "moved",
            {
                "mud.toml": manifest.format(open='from-machine = ["*"]\n'),
                "build/CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                "get_filename_component(CMAKE_SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)\n"
                "set(CMAKE_BINARY_DIR ${CMAKE_SOURCE_DIR}/out)\n"
                "project(moved CXX)\n"
                "list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/modules)\n"
                "find_package(Above REQUIRED)\n"
                "find_package(IxBase REQUIRED)\n"
                "add_executable(moved ${CMAKE_SOURCE_DIR}/main.cpp)\n"
                "target_link_libraries(moved PRIVATE base)\n",
                "modules/FindAbove.cmake": "set(Above_FOUND TRUE)\n",
                "main.cpp": BASE_MAIN,
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertRegex(run.out, "^base=[0-9]+\n$")
        self.assertTrue((proj / ".mud/build/dev/.mud-hook/found.txt").read_text().endswith("\n.\n"))
        self.assertRunsAgain(proj, run.out)
        (proj / "mud.toml").write_text(manifest.format(open=""), encoding="utf-8")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertRegex(run.out, "^base=[0-9]+\n$")
        self.assertRunsAgain(proj, run.out)

    def test_an_optional_lookup_is_not_blamed_for_another_failure(self):
        self.index()
        proj = self.make_project("reader", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(reader CXX)\n"
                              "find_package(custompkg QUIET)\n"
                              'message(FATAL_ERROR "the licence file is not here")\n'})
        ran = self.mud("build", cwd=proj)
        self.assertNotEqual(ran.code, 0, msg=repr(ran))
        self.assertIn("the licence file is not here", ran.err)
        self.assertEqual(_said(ran, "Missing"),
                         ["Missing `custompkg` (find_package, optional): mud add basic-find"],
                         msg=repr(ran))
        self.assertEqual(_said(ran, "help:"), [], msg=repr(ran))

    def test_a_variable_that_a_lookup_left_not_found_names_it(self):
        # OpenRCT2 on Windows: find_package(freetype REQUIRED), which CMake's FindFreetype.cmake lets
        # through: what it says is Freetype_FOUND. Then what it did not find is linked.
        self.index()
        proj = self.make_project("reader", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(reader CXX)\n"
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(custompkg REQUIRED)\nadd_library(reader STATIC reader.cpp)\n"
                              "target_link_libraries(reader ${CUSTOMPKG_LIBRARY})\n",
            "Findcustompkg.cmake": "find_library(CUSTOMPKG_LIBRARY NAMES no_such_library)\n"
                                   "include(FindPackageHandleStandardArgs)\n"
                                   "find_package_handle_standard_args(CustomPkg DEFAULT_MSG "
                                   "CUSTOMPKG_LIBRARY)\n",
            "reader.cpp": "int reader;\n"})
        ran = self.mud("build", cwd=proj)
        self.assertNotEqual(ran.code, 0, msg=repr(ran))
        self.assertIn("NOTFOUND", ran.err)
        self.assertEqual(_said(ran, "help:"),
                         ["help: CMake does not find `CUSTOMPKG_LIBRARY` on this machine: "
                          "mud add basic-find"],
                         msg=repr(ran))

    def test_a_module_that_never_says_it_found_anything_is_not_blamed(self):
        # FreeRDP's Findlibusb-1.0.cmake sets no libusb-1.0_FOUND, and CMake goes on after it.
        proj = self.make_project("quiet", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(quiet CXX)\n"
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(silent REQUIRED)\n"
                              'message(FATAL_ERROR "the licence file is not here")\n',
            "Findsilent.cmake": "set(SILENT_LIBRARIES m)\n"})
        ran = self.mud("build", cwd=proj)
        self.assertNotEqual(ran.code, 0, msg=repr(ran))
        self.assertIn("the licence file is not here", ran.err)
        self.assertIn("configuring `quiet` failed", ran.err)
        self.assertNotIn("`silent`", ran.err, msg=repr(ran))

    def test_a_second_lookup_of_a_package_loads_its_other_components(self):
        # pcsx2 and mumble look Qt up once for its libraries and again for its translation tools.
        machine = self.machine()
        config = self.tmp / "machine" / "lib" / "cmake" / "parts" / "parts-config.cmake"
        config.parent.mkdir(parents=True)
        config.write_text(
            "foreach(part IN LISTS parts_FIND_COMPONENTS)\n"
            "  add_library(parts::${part} INTERFACE IMPORTED)\n"
            "endforeach()\nset(parts_FOUND TRUE)\n", encoding="utf-8")
        proj = self.make_project(
            "twice",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\nproject(twice CXX)\n"
                    "find_package(parts COMPONENTS core REQUIRED)\n"
                    "find_package(parts COMPONENTS gui REQUIRED)\n"
                    "add_executable(twice main.cpp)\n"
                    "target_link_libraries(twice PRIVATE parts::core parts::gui)\n"
                ),
                "main.cpp": "int main() {}\n",
            },
        )
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertIn("Using 1 package from this machine", ran.err, msg=repr(ran))

    def test_the_users_environment_reaches_the_build(self):
        proj = self.make_project(
            "environ",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\nproject(environ CXX)\n"
                    'if(NOT "$ENV{READER_SETTING}" STREQUAL "from the user")\n'
                    '  message(FATAL_ERROR "READER_SETTING is \'$ENV{READER_SETTING}\'")\nendif()\n'
                    "add_executable(environ main.cpp)\n"
                ),
                "main.cpp": "#ifndef FROM_CXXFLAGS\n#error no CXXFLAGS\n#endif\nint main() {}\n",
            },
        )
        env = self.env()
        env["READER_SETTING"] = "from the user"
        env["CXXFLAGS"] = "-DFROM_CXXFLAGS"
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_a_compiler_variable_may_hold_arguments(self):
        # CMake takes the first word as the compiler and the rest as its arguments.
        compiler = "cl" if sys.platform == "win32" else "cc"
        if shutil.which(compiler) is None:
            self.skipTest(f"no {compiler} on the PATH")
        proj = self.make_project(
            "arguments",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(arguments C)\n"
                                  "add_executable(arguments main.c)\n",
                "main.c": "#include <stdio.h>\n"
                          'int main(void) { printf("%d\\n", FROM_CC); return 0; }\n',
            },
        )
        env = self.env()
        for value in ("1", "2"):
            env["CC"] = f"{compiler} -DFROM_CC={value}"
            ran = self.mud("run", cwd=proj, env=env)
            self.assertOk(ran)
            self.assertEqual(ran.out, value + "\n", msg=repr(ran))
        # An isolated build has no place for them: mud's toolchain file names a compiler alone.
        self.isolate(proj)
        refused = self.mud("build", cwd=proj, env=env)
        self.assertExit(refused, 1)
        message, _ = self.assertErrorFormat(refused, require_help=True)
        self.assertIn("environment variable CC is set to", message, msg=repr(refused))

    def test_a_download_without_a_hash_goes_through_and_is_counted(self):
        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                body = b"set(ANSWER 42)\n"
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, format, *args):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        proj = self.make_project(
            "fetches",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\nproject(fetches CXX)\n"
                    f"file(DOWNLOAD http://127.0.0.1:{server.server_address[1]}/answer.cmake "
                    "${CMAKE_BINARY_DIR}/answer.cmake)\n"
                    "include(${CMAKE_BINARY_DIR}/answer.cmake)\n"
                    "add_executable(fetches main.cpp)\n"
                    "target_compile_definitions(fetches PRIVATE ANSWER=${ANSWER})\n"
                ),
                "main.cpp": '#include <cstdio>\nint main() { std::printf("%d\\n", ANSWER); }\n',
            },
        )
        env = self.env()
        env["NO_PROXY"] = env["no_proxy"] = "127.0.0.1"
        ran = self.mud("run", cwd=proj, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "42\n", msg=repr(ran))
        self.assertIn("1 file its configure downloads, with no hash", ran.err, msg=repr(ran))
        self.assertTrue(_said(ran, "Finished")[0].endswith(", not isolated"), msg=repr(ran))

        # An edit of that file has the project configured once, by mud, which sees the downloads:
        # not by Ninja and then again.
        for file in ("answer", "again"):
            lists = proj / "CMakeLists.txt"
            text = lists.read_text(encoding="utf-8")
            lists.write_text(text + text.splitlines()[2].replace("answer.cmake", f"{file}.cmake") + "\n",
                             encoding="utf-8")
            built = self.mud("-v", "build", cwd=proj, env=env)
            self.assertOk(built)
            self.assertEqual((built.out + built.err).count("Build files have been written to"), 1,
                             msg=repr(built))
        self.assertIn("2 files its configure downloads, with no hash", built.err, msg=repr(built))


class OpenFetchContent(MudTestCase):
    def declaring(self, name, declare, uses="", main=BASE_MAIN):
        return self.make_project(
            name,
            {
                "CMakeLists.txt": (
                    f"cmake_minimum_required(VERSION 3.24)\nproject({name} CXX)\n"
                    f"include(FetchContent)\n{declare}\nFetchContent_MakeAvailable(mybase)\n"
                    f"add_executable({name} main.cpp)\n"
                    f"target_link_libraries({name} PRIVATE ix-base)\n{uses}"
                ),
                "main.cpp": main,
            },
        )

    def assertFellBack(self, ran):
        self.assertOk(ran)
        # An isolated build would not leave them to FetchContent: no advice to make it one.
        self.assertNotIn("to keep it so", ran.err, msg=repr(ran))
        said = [line for line in _said(ran, "Using") if "Using FetchContent for" in line]
        self.assertEqual(len(said), 1, msg=repr(ran))
        self.assertIn("as CMake does: mud's copies do not fit (", said[0], msg=repr(ran))

    def test_a_declared_library_is_built_in_the_store_and_pinned(self):
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring("pinned", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("Using mybase v1, declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))
        self.assertEqual(len(self.entries("mybase")), 1)

    def test_a_find_module_of_the_projects_that_declares_the_library(self):
        # vcpkg-tool has a Findfmt.cmake that asks FetchContent, and one that only asks for another package.
        url, rev = self.lib_repo("ix-base", tag="v1")
        self.registry({"ix-base": {"version": "1.2.0", "git": url, "rev": rev, "find": ["IxBase"]}})
        proj = self.make_project("modules", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(modules CXX)\n"
                              'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")\n'
                              "find_package(Outer REQUIRED)\n"
                              "add_executable(modules main.cpp)\n"
                              "target_link_libraries(modules PRIVATE ix-base)\n",
            "cmake/FindOuter.cmake": "if(NOT Outer_FIND_REQUIRED)\n  return()\nendif()\nfind_package(IxBase REQUIRED)\n"
                                     "add_library(outer INTERFACE)\n"
                                     'set_target_properties(outer PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/include")\n',
            "cmake/FindIxBase.cmake": "include(FetchContent)\n"
                                      f"FetchContent_Declare(IxBase GIT_REPOSITORY {url} GIT_TAG v1)\n"
                                      "FetchContent_MakeAvailable(IxBase)\n",
            "main.cpp": BASE_MAIN})
        for moved in (False, True):
            with self.subTest(moved=moved):
                if moved:
                    self.assertOk(self.mud("add", "ix-base", cwd=proj))
                ran = self.mud("run", cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
                self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))
                self.assertTrue(_said(ran, "Finished")[0].endswith(", no library from this machine"), msg=repr(ran))
                status = self.mud("status", cwd=proj)
                self.assertNotIn("this machine", status.out, msg=repr(status))
                self.assertIn("the project: cmake/FindOuter.cmake", status.out, msg=repr(status))

    def test_a_configure_that_fails_for_another_reason_does_not_blame_the_declared_library(self):
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring("lacks", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)",
                              uses="find_package(NowhereToBeFound REQUIRED)\n")
        ran = self.mud("run", cwd=proj)
        self.assertExit(ran, 1)
        self.assertIn("requires the CMake package `NowhereToBeFound`", ran.err, msg=repr(ran))
        self.assertNotIn("do not fit", ran.err, msg=repr(ran))
        lists = proj / "CMakeLists.txt"
        lists.write_text(lists.read_text(encoding="utf-8").replace("find_package(NowhereToBeFound REQUIRED)\n", ""),
                         encoding="utf-8")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))
        self.assertEqual(len(self.entries("mybase")), 1)

    def test_an_optional_lookup_of_another_version_is_the_reason_given(self):
        url, rev = self.lib_repo("ix-base", tag="v1")
        self.registry({"ix-base": {"version": "1.2.0", "git": url, "rev": rev, "find": ["IxBase"]}})
        proj = self.make_project("older", {
            "mud.toml": '[package]\nname = "older"\nversion = "0.1.0"\n[cmake]\nroot = "CMakeLists.txt"\n'
                        'from-machine = ["*"]\n[dependencies]\nix-base = "1.2.0"\n',
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(older CXX)\n"
                              "find_package(IxBase 3.1 QUIET CONFIG)\n"
                              "if(NOT IxBase_FOUND)\n  add_subdirectory(own-copy)\nendif()\n"
                              "add_executable(older main.cpp)\n",
            "main.cpp": "int main() {}\n"})
        built = self.mud("build", cwd=proj)
        self.assertExit(built, 1)
        self.assertIn("help: the project asks for `IxBase` 3.1, which mud's 1.2.0 does not satisfy", built.err,
                      msg=repr(built))

    def test_a_declaration_with_nothing_to_fetch_is_left_to_fetchcontent(self):
        self.registry({})
        bar = {"CMakeLists.txt": "add_library(bar INTERFACE)\n"
                                 "target_include_directories(bar INTERFACE .)\n",
               "bar.hpp": "#pragma once\ninline int bar_value() { return 42; }\n"}
        files = {
            "CMakeLists.txt":
                "cmake_minimum_required(VERSION 3.24)\nproject(local CXX)\n"
                "include(FetchContent)\n"
                "FetchContent_Declare(bar SOURCE_DIR ${CMAKE_SOURCE_DIR}/third_party/bar)\n"
                "FetchContent_MakeAvailable(bar)\n"
                "add_executable(local main.cpp)\ntarget_link_libraries(local PRIVATE bar)\n",
            "main.cpp": '#include <cstdio>\n#include "bar.hpp"\n'
                        'int main() { std::printf("bar=%d\\n", bar_value()); }\n',
            **{f"third_party/bar/{name}": text for name, text in bar.items()}}
        proj = self.make_project("local", files)
        for isolated in (False, True):
            with self.subTest(isolated=isolated):
                if isolated:
                    self.assertOk(self.mud("init", "--isolated", "--no-agents", cwd=proj))
                ran = self.mud("run", cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out, "bar=42\n", msg=repr(ran))
                self.assertIn("no library from this machine" if not isolated else ", isolated",
                              ran.err, msg=repr(ran))
                self.assertOk(self.mud("status", cwd=proj))

        # Content that a command of the project's makes: an open build runs it.
        files["CMakeLists.txt"] = files["CMakeLists.txt"].replace(
            "SOURCE_DIR ${CMAKE_SOURCE_DIR}/third_party/bar",
            "DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory "
            "${CMAKE_SOURCE_DIR}/third_party/bar <SOURCE_DIR>")
        ran = self.mud("run", cwd=self.make_project("made", files))
        self.assertOk(ran)
        self.assertEqual(ran.out, "bar=42\n", msg=repr(ran))

    def test_a_library_mud_cannot_build_is_left_to_fetchcontent(self):
        # It builds only in a clone, and mud keeps a source without its history.
        url, _ = self.lib_repo("ix-base", tag="v1")
        source = self.tmp / "libs" / "ix-base"
        cmake = (source / "CMakeLists.txt").read_text(encoding="utf-8")
        self.lib_commit("ix-base", {
            "CMakeLists.txt": cmake + '\nif(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")\n'
                                      '  message(FATAL_ERROR "needs its history")\nendif()\n'})
        self.registry({})
        proj = self.declaring(
            "cloned", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG main)")
        ran = self.mud("run", cwd=proj)
        self.assertFellBack(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        # Remembered: the next build asks nothing again and says nothing of it.
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Using FetchContent", again.err, msg=repr(again))
        self.assertNotIn("Configuring", again.err, msg=repr(again))

    def test_a_library_the_project_patches_is_the_patched_one(self):
        # It builds without its patch too, and would then not be what plain CMake builds.
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring(
            "changed",
            f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1\n"
            "  PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/patch.cmake)")
        (proj / "patch.cmake").write_text(
            "file(GLOB_RECURSE files *.cpp *.hpp)\n"
            "foreach(file IN LISTS files)\n  file(READ ${file} text)\n"
            '  string(REPLACE 101 202 text "${text}")\n  file(WRITE ${file} "${text}")\n'
            "endforeach()\n", encoding="utf-8")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=202\n", msg=repr(ran))
        self.assertIn("in the project's build (its declaration patches it: ", ran.err, msg=repr(ran))
        self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))
        self.assertRunsAgain(proj, "base=202\n")

    def test_a_library_that_requires_a_package_of_the_machine_is_built_with_the_project(self):
        # flameshot and Notepad Next declare Qt libraries: the project takes Qt from the machine,
        # and so must they, not from a second Qt built from the index.
        qt_url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry({"basic-find": {"version": "1.0.0", "git": qt_url, "tag": "v1", "rev": rev,
                                      "find": ["custompkg"]}})
        url, _ = self.lib_repo("ix-base", tag="v1")
        cmake = (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.lib_commit("ix-base", {
            "CMakeLists.txt": cmake + "\nfind_package(custompkg REQUIRED)\n"})
        prefix = self.make_project("machine", {
            "lib/cmake/custompkg/custompkg-config.cmake": CONFIG.format(name="custompkg")})
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        proj = self.declaring("needy",
                              f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG main)")
        ran = self.mud("run", cwd=proj, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("in the project's build (it requires `basic-find`, which comes from this "
                      "machine)", ran.err, msg=repr(ran))
        self.assertNotIn("Using FetchContent", ran.err, msg=repr(ran))
        self.assertEqual(self.entries("basic-find"), [])
        self.assertRunsAgain(proj, "base=101\n", env)

    def test_a_build_that_fails_with_muds_copy_is_tried_with_fetchcontents(self):
        # The project reads a file of the library's source by its place beside the build folder,
        # which only FetchContent's own copy has.
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring(
            "beside", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)",
            uses="target_include_directories(beside PRIVATE "
                 "${CMAKE_BINARY_DIR}/_deps/mybase-src/src)\n",
            main='#include "ix_base.cpp"\n#include <cstdio>\n'
                 'int main() { std::printf("base=%d\\n", g_ix_base_token); }\n')
        ran = self.mud("run", cwd=proj)
        self.assertFellBack(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertRunsAgain(proj, "base=101\n")

    def test_the_tree_of_a_profile_left_to_fetchcontent(self):
        """Its release build has the pin, which the dev build does not use."""
        url, rev = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring(
            "leaves", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)",
            uses='if(CMAKE_BUILD_TYPE STREQUAL "Debug")\n'
                 "  get_target_property(imported ix-base IMPORTED)\n  if(imported)\n"
                 '    message(FATAL_ERROR "needs the target built here")\n  endif()\nendif()\n')
        self.assertOk(self.mud("build", "--release", cwd=proj))
        self.assertFellBack(self.mud("build", cwd=proj))
        tree = self.mud("tree", cwd=proj)
        self.assertOk(tree)
        self.assertEqual(tree.out, f"leaves\n  mybase {rev[:10]} (FetchContent, not mud's copy)\n")
        self.assertEqual(tree.err, "")

    def test_when_fetchcontent_fails_too_cmake_says_why(self):
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring(
            "nowhere", f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG no-such-tag)")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, _ = self.assertErrorFormat(failed)
        self.assertNotIn("neither a dependency", failed.err, msg=repr(failed))
        self.assertIn("no-such-tag", failed.err, msg=repr(failed))

    def test_a_failure_to_leave_the_copies_comes_after_why_they_were_left(self):
        # Once mud has built what it declares, its configure asks for that with a patch, and puts a
        # folder where mud is to write that the project is left to FetchContent.
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        proj = self.declaring("turns", (
            'set(patch "")\n'
            'if(EXISTS "${CMAKE_SOURCE_DIR}/once")\n  set(patch PATCH_COMMAND git apply fix.patch)\n'
            '  file(REMOVE "${CMAKE_SOURCE_DIR}/.mud/state.json")\n'
            '  file(WRITE "${CMAKE_SOURCE_DIR}/.mud/state.json/in-the-way" "")\nendif()\n'
            'file(WRITE "${CMAKE_SOURCE_DIR}/once" "")\n'
            f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1 ${{patch}})"))
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertRegex(message, r"its configure did not take what mud built.*; cannot write .*state\.json: ",
                         msg=repr(failed))
        self.assertIn("help: add it to mud.toml with the settings it needs", failed.err, msg=repr(failed))

    def test_a_profile_left_to_fetchcontent_keeps_the_pins_of_the_other(self):
        # Only the release build needs the target built here. The branch the project declares has
        # moved since dev pinned it, and dev stays at its commit, as mud.lock says.
        url, pinned = self.lib_repo("ix-base", tag="v1")
        source = (self.tmp / "libs" / "ix-base" / "src" / "ix_base.cpp").read_text(encoding="utf-8")
        self.registry({})
        declare = "FetchContent_Declare({} GIT_REPOSITORY {} GIT_TAG main)"
        needs = ('if(CMAKE_BUILD_TYPE STREQUAL "Release")\n'
                 "  get_target_property(imported ix-base IMPORTED)\n  if(imported)\n"
                 '    message(FATAL_ERROR "needs the target built here")\n  endif()\nendif()\n')
        written = self.declaring("written", declare.format("mybase", url), uses=needs)
        # As CPM.cmake declares: no file of the project spells the source out.
        called = self.declaring(
            "called", "function(declare name url)\n  " + declare.format("${name}", "${url}") +
                      f"\nendfunction()\ndeclare(mybase {url})", uses=needs)
        for proj in (written, called):
            ran = self.mud("run", cwd=proj)
            self.assertOk(ran)
            self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        # One project has committed its lockfile.
        (written / "mud.lock").write_bytes((written / ".mud" / "mud.lock").read_bytes())
        self.lib_commit("ix-base", {"src/ix_base.cpp": source.replace("101", "102")})
        for proj, lock in ((written, "mud.lock"), (called, ".mud/mud.lock")):
            with self.subTest(proj.name):
                before = (proj / lock).read_bytes()
                self.assertIn(pinned.encode(), before)
                released = self.mud("run", "--release", cwd=proj)
                self.assertFellBack(released)
                self.assertEqual(released.out, "base=102\n", msg=repr(released))
                self.assertEqual((proj / lock).read_bytes(), before)
                status = self.mud("status", cwd=proj)
                self.assertIn("FetchContent, built by mud", status.out, msg=repr(status))
                ran = self.mud("run", cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
                self.assertEqual((proj / lock).read_bytes(), before)
