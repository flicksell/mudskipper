"""End-to-end tests of adoption: `mud init` in a CMake project that finds a package on the
machine, `mud status`, and moving that package to mud with `mud add` (docs/adopting.md)."""

import os
import subprocess
import unittest

from mudtest import MudTestCase

CONFIG = """\
add_library(custompkg::custompkg INTERFACE IMPORTED)
set_target_properties(custompkg::custompkg PROPERTIES
  INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/../../../include")
set(custompkg_FOUND TRUE)
"""

CMAKELISTS = """\
cmake_minimum_required(VERSION 3.20)
project(adoptee CXX)
find_package(custompkg REQUIRED)
find_package(NotOnThisMachine QUIET)
add_executable(adoptee main.cpp)
target_link_libraries(adoptee PRIVATE custompkg::custompkg)
"""

MAIN = """\
#include <basic_find.hpp>
#include <cstdio>
int main() { std::printf("value=%d\\n", basic_find_value()); }
"""


class AdoptionTest(MudTestCase):
    def machine_prefix(self):
        """A package `custompkg` installed on "the machine": a config file and a header whose
        function returns 7 (the index's basic-find returns 66)."""
        prefix = self.make_project(
            "machine",
            {
                "lib/cmake/custompkg/custompkg-config.cmake": CONFIG,
                "include/basic_find.hpp": "#pragma once\ninline int basic_find_value() { return 7; }\n",
            },
        )
        return prefix

    def test_init_leaves_the_machine_package_to_the_machine_and_add_moves_it(self):
        url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry(
            {"basic-find": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev,
                            "find": ["custompkg"]}}
        )
        prefix = self.machine_prefix()
        proj = self.make_project("adoptee", {"CMakeLists.txt": CMAKELISTS, "main.cpp": MAIN})
        machine = self.env()
        machine["CMAKE_PREFIX_PATH"] = str(prefix)

        res = self.mud("init", cwd=proj, env=machine)
        self.assertOk(res)
        self.assertStatusLine(res, "Observing")
        self.assertStatusLine(res, "Creating")
        # Nothing but mud.toml, .gitignore and AGENTS.md is left behind, .mud/ included.
        self.assertEqual(sorted(p.name for p in proj.iterdir()),
                         [".gitignore", "AGENTS.md", "CMakeLists.txt", "main.cpp", "mud.toml"])
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('from-machine = ["custompkg"]', text)
        self.assertNotIn("NotOnThisMachine", text)
        # The table: where it came from, and that the index has it.
        row = next(line for line in res.out.splitlines() if line.startswith("custompkg "))
        self.assertIn("this machine", row)
        self.assertIn("mud add basic-find", row)

        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))
        self.assertIn("1 package from this machine", ran.err)

        status = self.mud("status", cwd=proj, env=machine)
        self.assertOk(status)
        row = next(line for line in status.out.splitlines() if line.startswith("custompkg "))
        self.assertIn("not isolated", row)
        self.assertIn("mud add basic-find", row)

        # Moving it: one step, and the machine's copy is no longer used. An entry that is the
        # dependency's own name goes too.
        manifest_path = proj / "mud.toml"
        manifest_path.write_text(
            manifest_path.read_text(encoding="utf-8").replace(
                'from-machine = ["custompkg"]', 'from-machine = ["custompkg", "basic-find"]'),
            encoding="utf-8")
        added = self.mud("add", "basic-find", cwd=proj, env=machine)
        self.assertOk(added)
        self.assertStatusLine(added, "Removing")
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertNotIn('"custompkg"', text)
        self.assertNotIn('from-machine = ["basic-find"]', text)
        self.assertEqual(added.err.count("Removing"), 2, msg=repr(added))
        self.assertIn("basic-find", text)
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=66\n", msg=repr(ran))
        self.assertNotIn("from this machine", ran.err)
        status = self.mud("status", cwd=proj)
        self.assertOk(status)
        row = next(line for line in status.out.splitlines() if line.startswith("basic-find "))
        self.assertIn("mud store", row)

    def test_init_does_not_take_from_the_machine_what_cpm_downloads(self):
        # tracy on a Mac with Homebrew's zstd: CPM.cmake looks on the machine only when asked to,
        # and the machine's package has other targets than the source the project is written for.
        url, rev = self.lib_repo("ix-base")
        prefix = self.make_project("machine", {
            "lib/cmake/ixbase/ixbase-config.cmake":
                "add_library(ixbase::other INTERFACE IMPORTED)\nset(ixbase_FOUND TRUE)\n"})
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        proj = self.make_project("cpm", {
            "CMakeLists.txt": f"""\
cmake_minimum_required(VERSION 3.24)
project(cpm CXX)
include(FetchContent)
function(CPMAddPackage)
  cmake_parse_arguments(CPM_ARGS "" "NAME;URL;TAG" "" ${{ARGN}})
  if(CPM_USE_LOCAL_PACKAGES)
    find_package(${{CPM_ARGS_NAME}} QUIET)
    if(${{CPM_ARGS_NAME}}_FOUND)
      return()
    endif()
  endif()
  FetchContent_Declare(${{CPM_ARGS_NAME}} GIT_REPOSITORY ${{CPM_ARGS_URL}} GIT_TAG ${{CPM_ARGS_TAG}})
  FetchContent_MakeAvailable(${{CPM_ARGS_NAME}})
endfunction()
CPMAddPackage(NAME ixbase URL {url} TAG {rev})
add_executable(app main.cpp)
target_link_libraries(app PRIVATE ix-base)
""",
            "main.cpp": "#include <cstdio>\n#include \"ix_base.hpp\"\n"
                        "int main() { std::printf(\"base=%d\\n\", ix_base_value()); }\n"})
        res = self.mud("init", cwd=proj, env=env)
        self.assertOk(res)
        # Git may be listed: FetchContent looks it up.
        self.assertNotIn('"ixbase"', (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertRegex(res.out, r"(?m)^ixbase +FetchContent", msg=repr(res))
        ran = self.mud("run", cwd=proj, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))

    def test_init_isolates_a_project_that_patches_a_declared_library(self):
        # tracy patches what it declares: the library is built with the project, patched.
        url, _ = self.lib_repo("ix-base", tag="v1")
        cmake = (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.lib_commit("ix-base", {
            "CMakeLists.txt": cmake + '\nif(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/patched")\n'
                                      '  message(FATAL_ERROR "needs its patch")\nendif()\n'})
        self.registry({})
        proj = self.make_project("patches", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(patches CXX)\n"
                              "include(FetchContent)\n"
                              f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG main\n"
                              "  PATCH_COMMAND ${CMAKE_COMMAND} -E touch patched)\n"
                              "FetchContent_MakeAvailable(mybase)\n"
                              "add_executable(app main.cpp)\n"
                              "target_link_libraries(app PRIVATE ix-base)\n",
            "main.cpp": "#include <cstdio>\n#include \"ix_base.hpp\"\n"
                        "int main() { std::printf(\"base=%d\\n\", ix_base_value()); }\n"})
        res = self.mud("init", cwd=proj)
        self.assertOk(res)
        self.assertNotIn("everything stays this machine's", res.err, msg=repr(res))
        self.assertNotIn('"*"', (proj / "mud.toml").read_text(encoding="utf-8"))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))

    def test_init_takes_the_options_of_the_projects_cmake(self):
        # A project that configures only with an option of its own (86Box and USE_QT6).
        proj = self.make_project("choosy", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(choosy CXX)\n"
                              'if(NOT USE_NEW OR USE_OLD OR NOT "${WORDS}" STREQUAL "a \\"b\\"=c")\n'
                              '  message(FATAL_ERROR "choose one")\nendif()\n'
                              "add_executable(choosy main.cpp)\n",
            "main.cpp": "int main() {}\n"})
        options = ["-DUSE_NEW:BOOL=ON", "-D", "USE_OLD=OFF", '-DWORDS=a "b"=c']
        self.assertExit(self.mud("init", cwd=proj), 1)
        self.assertFalse((proj / "mud.toml").exists())
        self.assertOk(self.mud("init", *options, cwd=proj))
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('options = { USE_NEW = true, USE_OLD = false, WORDS = "a \\"b\\"=c" }\n', text)
        self.assertOk(self.mud("build", cwd=proj))
        again = self.mud("init", "-DUSE_NEW=OFF", cwd=proj)
        self.assertExit(again, 2)
        self.assertIn("there is a mud.toml already", again.err)
        self.assertEqual((proj / "mud.toml").read_text(encoding="utf-8"), text)
        # Without a look at the machine too.
        (proj / "mud.toml").unlink()
        self.assertOk(self.mud("init", "--isolated", *options, cwd=proj))
        self.assertEqual((proj / "mud.toml").read_text(encoding="utf-8"), text)
        for wrong, where in (("-DUSE_NEW", proj), ("-D=ON", proj), ("-DA=1", self.make_project("no", {}))):
            with self.subTest(wrong):
                if where == proj:
                    (proj / "mud.toml").unlink(missing_ok=True)
                self.assertExit(self.mud("init", wrong, cwd=where), 2)

    def test_init_leaves_what_an_isolated_build_refuses_to_cmake(self):
        # endless-sky sets vcpkg's toolchain file before project(). What `mud init` writes builds.
        prefix = self.machine_prefix().as_posix()
        toolchain = self.make_project("own", {"own.cmake": "set(FROM_OWN 1)\n"}) / "own.cmake"
        for name, before, why in (
            ("sets", f'set(CMAKE_TOOLCHAIN_FILE "{toolchain.as_posix()}")\n',
             "sets CMAKE_TOOLCHAIN_FILE before project()"),
            ("chooses", f'if(TRUE)\n  set(CMAKE_TOOLCHAIN_FILE "{toolchain.as_posix()}")\nendif()\n',
             "it chooses the toolchain file `"),
            ("prefers", f'if(TRUE)\n  set(CMAKE_TOOLCHAIN_FILE "{toolchain.as_posix()}" CACHE STRING "")\n'
             "endif()\n",
             "it chooses the toolchain file `"),
            ("searches", f'set(CMAKE_PREFIX_PATH "{prefix}")\nset(FROM_OWN 1)\n',
             "sets CMAKE_PREFIX_PATH before project()"),
        ):
            with self.subTest(name):
                proj = self.make_project(name, {
                    "CMakeLists.txt": f"cmake_minimum_required(VERSION 3.20)\n{before}"
                                      f"project({name} CXX)\nadd_executable({name} main.cpp)\n"
                                      f"target_compile_definitions({name} PRIVATE $<$<BOOL:"
                                      "${FROM_OWN}>:OWN>)\n",
                    "main.cpp": "#ifndef OWN\n#error not the project's own\n#endif\nint main() {}\n"})
                res = self.mud("init", cwd=proj)
                self.assertOk(res)
                self.assertIn("everything stays this machine's: ", res.err, msg=repr(res))
                self.assertIn(why, res.err, msg=repr(res))
                self.assertOk(self.mud("build", cwd=proj))

    def test_a_vcpkg_of_the_projects_own_comes_before_the_one_of_vcpkg_root(self):
        # endless-sky at a Visual Studio prompt, which sets VCPKG_ROOT to Visual Studio's own.
        prompt = self.make_project("studio", {
            "scripts/buildsystems/vcpkg.cmake": 'message(FATAL_ERROR "another vcpkg")\n'})
        env = self.env()
        env["VCPKG_ROOT"] = str(prompt)
        files = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nif(TRUE)\n"
                              '  set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/vcpkg.cmake"\n'
                              '    CACHE STRING "")\nendif()\nproject(own CXX)\n'
                              'if(NOT OWN_VCPKG)\n  message(FATAL_ERROR "no vcpkg")\nendif()\n'
                              "add_executable(own main.cpp)\n",
            "vcpkg/vcpkg.cmake": "set(OWN_VCPKG 1)\n", "vcpkg.json": "{}\n",
            "main.cpp": "int main() {}\n"}
        self.assertOk(self.mud("build", cwd=self.make_project("open", files), env=env))
        proj = self.make_project("listed", files)
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertNotIn("toolchain =", (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_whose_failure_it_is_is_asked_in_the_users_environment(self):
        # endless-sky looks Git up before project(). On Windows it is on the user's PATH alone.
        folder = self.make_project("programs", {"mud-users-tool.exe": "#!/bin/sh\n"})
        (folder / "mud-users-tool.exe").chmod(0o755)
        env = self.env()
        env["PATH"] = str(folder) + os.pathsep + env["PATH"]
        proj = self.make_project("early", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                              "function(bootstrap)\n  find_program(TOOL mud-users-tool.exe)\n"
                              '  if(NOT TOOL)\n    message(FATAL_ERROR "no tool")\n  endif()\n'
                              "endfunction()\nbootstrap()\nproject(early CXX)\n"
                              "add_executable(early main.cpp)\n",
            "main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertIn('from-machine = ["*"]', (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_a_package_manager_run_by_the_toolchain_file_has_its_own_toolchain(self):
        # vcpkg on Linux: its toolchain file configures a project of vcpkg's with vcpkg's own
        # toolchain file, for which CMake 4.5 took mud's from the environment.
        tools = self.make_project("manager", {
            "own.cmake": "",
            "port/CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(port CXX)\n"
                                   'if(NOT "$ENV{CMAKE_TOOLCHAIN_FILE}" STREQUAL "")\n'
                                   '  message(FATAL_ERROR "reads $ENV{CMAKE_TOOLCHAIN_FILE}")\n'
                                   "endif()\n",
            "manager.cmake":
                "get_property(trying GLOBAL PROPERTY IN_TRY_COMPILE)\n"
                'if(NOT trying AND NOT EXISTS "${CMAKE_BINARY_DIR}/port/CMakeCache.txt")\n'
                '  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/port"\n'
                '    -B "${CMAKE_BINARY_DIR}/port" -G Ninja "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"\n'
                '    "-DCMAKE_TOOLCHAIN_FILE=${CMAKE_CURRENT_LIST_DIR}/own.cmake"\n'
                '    "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}" RESULT_VARIABLE failed)\n'
                "  if(failed)\n"
                '    message(FATAL_ERROR "the package manager could not build")\n'
                "  endif()\nendif()\n"})
        proj = self.make_project("managed", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(managed CXX)\n"
                              "add_executable(managed main.cpp)\n",
            "main.cpp": "int main() {}\n"})
        env = self.env()
        env["CMAKE_TOOLCHAIN_FILE"] = str(tools / "manager.cmake")
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertIn("toolchain = ", (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_adding_from_a_source_takes_the_names_of_the_index_entry_off_the_list(self):
        # The entry's settings hold for a source of the user's own too (docs/contracts/index.md).
        url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry(
            {"basic-find": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev,
                            "find": ["custompkg"]}}
        )
        proj = self.make_project("sourced", {
            "CMakeLists.txt": CMAKELISTS, "main.cpp": MAIN,
            "mud.toml": '[package]\nname = "sourced"\nversion = "0.1.0"\n\n[cmake]\n'
                        'root = "CMakeLists.txt"\nfrom-machine = ["custompkg", "Other"]\n'})
        added = self.mud("add", "basic-find", "--git", url, "--tag", "v1", cwd=proj)
        self.assertOk(added)
        self.assertIn("Removing custompkg from [cmake] from-machine", added.err, msg=repr(added))
        self.assertIn('from-machine = ["Other"]', (proj / "mud.toml").read_text(encoding="utf-8"))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=66\n", msg=repr(ran))

    def test_a_listed_package_the_machine_lacks_is_reported(self):
        proj = self.make_project(
            "lacks",
            {
                "CMakeLists.txt": CMAKELISTS,
                "main.cpp": MAIN,
                "mud.toml": '[package]\nname = "lacks"\nversion = "0.1.0"\n\n[cmake]\n'
                            'root = "CMakeLists.txt"\nfrom-machine = ["custompkg"]\n',
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`custompkg`, which CMake does not find on this machine", message)

    def test_init_says_when_the_project_does_not_configure_here_at_all(self):
        proj = self.make_project(
            "broken",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(broken CXX)\n"
                                  "find_package(NotOnThisMachine REQUIRED)\n",
            },
        )
        res = self.mud("init", cwd=proj)
        self.assertExit(res, 1)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertIn("with mud or without", message)
        self.assertEqual(sorted(p.name for p in proj.iterdir()), ["CMakeLists.txt"])

    def test_status_before_any_build(self):
        proj = self.make_project(
            "fresh",
            {
                "CMakeLists.txt": CMAKELISTS,
                "mud.toml": '[package]\nname = "fresh"\nversion = "0.1.0"\n\n[cmake]\n'
                            'root = "CMakeLists.txt"\nfrom-machine = ["custompkg"]\n',
            },
        )
        res = self.mud("status", cwd=proj)
        self.assertOk(res)
        self.assertIn("custompkg", res.out)
        self.assertStatusLine(res, "Note")

    def test_init_leaves_the_projects_own_find_path_to_the_machine(self):
        prefix = self.machine_prefix()
        proj = self.make_project(
            "own-find",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(ownfind CXX)\n"
                                  "find_path(BASIC_FIND_INCLUDE_DIR basic_find.hpp)\n"
                                  "if(NOT BASIC_FIND_INCLUDE_DIR)\n"
                                  "  message(FATAL_ERROR \"basic_find.hpp not found\")\nendif()\n"
                                  "add_executable(ownfind main.cpp)\n"
                                  "target_include_directories(ownfind PRIVATE "
                                  "${BASIC_FIND_INCLUDE_DIR})\n",
                "main.cpp": MAIN,
            },
        )
        machine = self.env()
        machine["CMAKE_PREFIX_PATH"] = str(prefix)
        res = self.mud("init", cwd=proj, env=machine)
        self.assertOk(res)
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('variables-from-machine = ["BASIC_FIND_INCLUDE_DIR"]', text)
        ran = self.mud("run", cwd=proj, env=machine)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))

    def test_init_leaves_a_declaration_of_a_folder_to_fetchcontent(self):
        proj = self.make_project("folder", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(folder CXX)\n"
                              "include(FetchContent)\n"
                              "FetchContent_Declare(bar SOURCE_DIR ${CMAKE_SOURCE_DIR}/bar)\n"
                              "FetchContent_MakeAvailable(bar)\n"
                              "add_executable(folder main.cpp)\n",
            "bar/CMakeLists.txt": "add_library(bar INTERFACE)\n",
            "main.cpp": "int main() { return 0; }\n",
        })
        res = self.mud("init", cwd=proj)
        self.assertOk(res)
        [row] = [line for line in res.out.splitlines() if line.startswith("bar ")]
        self.assertEqual(row.split(maxsplit=1)[1], "a folder of the project's, through FetchContent")
        self.assertOk(self.mud("build", cwd=proj))

    def test_init_and_status_refuse_a_linked_mud_folder(self):
        if os.name == "nt":
            self.skipTest("symbolic links need privileges on Windows")
        outside = self.make_project("outside", {"observe/keep.txt": "keep\n"})
        proj = self.make_project("linked", {"CMakeLists.txt": CMAKELISTS, "main.cpp": MAIN})
        os.symlink(outside, proj / ".mud")
        for command in ("init", "status"):
            with self.subTest(command=command):
                res = self.mud(command, cwd=proj)
                self.assertFailed(res)
                self.assertErrorFormat(res)
                self.assertIn(".mud", res.err, msg=repr(res))
        self.assertTrue((outside / "observe" / "keep.txt").exists())
        self.assertFalse((proj / "mud.toml").exists())


MISSING = """\
cmake_minimum_required(VERSION 3.20)
project(missing C)
include(CheckIncludeFile)
find_package(PkgConfig QUIET)
if(PKG_CONFIG_FOUND)
  pkg_check_modules(SIX sixfake)
endif()
find_library(OPEN_LIBRARY NAMES openfake)
check_include_file(pcrefake.h HAVE_PCREFAKE_H)
find_program(LUAFAKE_PROGRAM NAMES luafake)
find_package(custompkg)
if(NOT custompkg_FOUND)
  message(FATAL_ERROR "custompkg is required")
endif()
"""


class MissingLookupsTest(MudTestCase):
    """Lookups mud answers "not found" that the index could answer are named, with `mud add`,
    the one the error names first (wrapped.md, "Lookups answered not found")."""

    def index_of_fakes(self):
        entries = {}
        for package, fixture, find in (
            ("basic-find", "basic-find", ["custompkg"]),
            ("sixfake", "basic-leaf", None),
            ("openfake", "basic-dev", None),
            ("pcrefake", "basic-mid", None),
            ("luafake", "basic-cpp", None),
        ):
            url, rev = self.lib_repo(fixture, tag="v1", branch="main")
            entry = {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}
            if find:
                entry["find"] = find
            entries[package] = entry
        self.registry(entries)

    def test_each_kind_of_lookup_answered_not_found_is_named(self):
        # The same in both kinds of build: refused in an isolated one, not on this machine in an
        # open one, where CMake's configure log (4.1 and newer) has the project's own finds.
        self.index_of_fakes()
        for isolated in (True, False):
            with self.subTest(isolated=isolated):
                self.check_each_kind(isolated, isolated or self.cmake_version() >= (4, 1))

    def check_each_kind(self, isolated, finds):
        proj = self.make_project("missing-" + str(isolated).lower(), {"CMakeLists.txt": MISSING})
        if isolated:
            self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        missing = [line.strip() for line in res.err.splitlines()
                   if line.startswith("     Missing ")]
        # The one CMake's error names comes first.
        self.assertTrue(missing and "`custompkg`" in missing[0], msg=repr(res))
        self.assertIn("mud add basic-find", missing[0])
        text = "\n".join(missing)
        if finds:
            self.assertIn("`OPEN_LIBRARY` (find_library of openfake, optional): mud add openfake",
                          text)
            self.assertIn("`LUAFAKE_PROGRAM` (find_program of luafake, optional): mud add luafake",
                          text)
        self.assertIn("`pcrefake.h` (check_include_file, optional): mud add pcrefake", text)
        if os.name != "nt":
            self.assertIn("`sixfake` (pkg-config, optional): mud add sixfake", text)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("mud add basic-find", help_line)
        # Nothing was added.
        self.assertFalse((proj / "mud.lock").exists())

        status = self.mud("status", cwd=proj)
        self.assertOk(status)
        own_finds = (("OPEN_LIBRARY", "openfake"), ("LUAFAKE_PROGRAM", "luafake"))
        for name, package in (("custompkg", "basic-find"), ("pcrefake.h", "pcrefake"),
                              *(own_finds if finds else ())):
            row = next(line for line in status.out.splitlines() if line.startswith(name + " "))
            self.assertIn("not found", row)
            self.assertIn("mud add " + package, row)

    def missing_lines(self, res):
        return [line.strip()[len("Missing "):] for line in res.err.splitlines()
                if line.startswith("     Missing ")]

    def test_a_lookup_nested_in_the_projects_own_find_module_is_named(self):
        # RPCS3: its own FindZLIB.cmake looks ZLIB up again, and that lookup is the one mud
        # answers "not found" (docs/notes/held-out-projects.md, N2).
        self.index_of_fakes()
        proj = self.make_project("nested", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(nested C)\n"
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)\n"
                              "add_subdirectory(sub)\n",
            "cmake/Findcustompkg.cmake": "list(REMOVE_ITEM CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})\n"
                                         "find_package(custompkg)\n"
                                         "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})\n",
            "sub/CMakeLists.txt": "find_package(custompkg QUIET REQUIRED)\n",
        })
        self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("`custompkg` (find_package): mud add basic-find", self.missing_lines(res),
                      msg=repr(res))
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn('mud answered `custompkg` "not found": mud add basic-find', help_line)

    def test_a_required_lookup_that_is_the_error_keeps_the_other_missing_lines(self):
        self.index_of_fakes()
        proj = self.make_project("required", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(required C)\n"
                              "find_package(OpenFake)\nfind_package(custompkg REQUIRED)\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        # The error names custompkg itself.
        self.assertEqual(self.missing_lines(res),
                         ["`OpenFake` (find_package, optional): mud add openfake"], msg=repr(res))
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("requires the CMake package `custompkg`", message)
        self.assertIn("mud add basic-find", help_line)

    def installs(self, text):
        """The table of what this test's index entries install, beside them."""
        table = self.tmp / "registry" / "measured" / "installs.txt"
        table.parent.mkdir()
        table.write_text(text, encoding="utf-8")

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    def test_a_pkg_config_module_is_named_by_what_entries_install(self):
        # notcurses asks for ncursesw, which the index's ncurses installs (N7).
        self.index_of_fakes()
        self.installs("openfake 1.0.0 pc=fakessl-mod,other include=fakessl\n")
        proj = self.make_project("module", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(module C)\n"
                              "find_package(PkgConfig REQUIRED)\n"
                              "pkg_search_module(SSL REQUIRED tinyssl fakessl-mod)\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        missing = self.missing_lines(res)
        # Of the two the error names, the one the index has comes first.
        self.assertEqual(missing[0], "`fakessl-mod` (pkg-config, optional): mud add openfake",
                         msg=repr(res))
        self.assertIn("`tinyssl` (pkg-config, optional): install it", missing[1])
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("mud add openfake", help_line)

    def test_a_failed_build_names_the_lookup_whose_header_is_missing(self):
        # thrift: OpenSSL optional and not found, then openssl/ssl.h does not compile (N12).
        self.index_of_fakes()
        self.installs("openfake 1.0.0 include=fakessl\n")
        proj = self.make_project("compileafter", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(compileafter C)\n"
                              "find_package(custompkg)\nfind_package(OpenFake)\n"
                              "add_executable(a a.c)\n",
            "a.c": "#include <fakessl/ssl.h>\nint main(void) { return 0; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        # Only the lookup the failure names: custompkg is not found too, and explains nothing.
        self.assertEqual(self.missing_lines(res),
                         ["`OpenFake` (find_package, optional): mud add openfake"], msg=repr(res))
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertTrue(message.endswith("building `compileafter` failed"), msg=message)
        self.assertIn("CMake does not find `OpenFake` on this machine: mud add openfake", help_line)

        # A build that fails for another reason names nothing.
        (proj / "a.c").write_text("int main(void) { return }\n", encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertEqual(self.missing_lines(res), [], msg=repr(res))

    def test_init_names_what_the_machine_lacks_and_the_index_has(self):
        self.index_of_fakes()
        proj = self.make_project(
            "missing-init",
            {"CMakeLists.txt": MISSING.replace("message(FATAL_ERROR", "message(STATUS")})
        res = self.mud("init", cwd=proj)
        self.assertOk(res)
        for name, package in (("custompkg", "basic-find"), ("OPEN_LIBRARY", "openfake"),
                              ("pcrefake.h", "pcrefake")):
            row = next(line for line in res.out.splitlines() if line.startswith(name + " "))
            self.assertIn("mud add " + package, row)
        # Moving them stays the user's choice: none is a dependency.
        self.assertNotIn("[dependencies]", (proj / "mud.toml").read_text(encoding="utf-8"))


class EnvironmentAndCmakePkgConfigTest(MudTestCase):
    def test_environment_reaches_the_builds_programs_only_when_listed(self):
        script = "file(WRITE \"${OUT}\" \"catalog=$ENV{XML_CATALOG_FILES}\")\n"
        proj = self.make_project(
            "env",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(env NONE)\n"
                                  "add_custom_target(seen ALL COMMAND ${CMAKE_COMMAND} "
                                  "-DOUT=${CMAKE_BINARY_DIR}/seen.txt "
                                  "-P ${CMAKE_SOURCE_DIR}/seen.cmake)\n",
                "seen.cmake": script,
                "mud.toml": '[package]\nname = "env"\nversion = "0.1.0"\n\n[cmake]\n'
                            'root = "CMakeLists.txt"\n',
            },
        )
        env = self.env()
        env["XML_CATALOG_FILES"] = "/somewhere/catalog"
        self.assertOk(self.mud("build", cwd=proj, env=env))
        seen = proj / ".mud" / "build" / "dev" / "seen.txt"
        self.assertEqual(seen.read_text(encoding="utf-8"), "catalog=")
        manifest = proj / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8") +
                            'environment = ["XML_CATALOG_FILES"]\n', encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj, env=env))
        self.assertEqual(seen.read_text(encoding="utf-8"), "catalog=/somewhere/catalog")

    def test_init_writes_the_catalog_variable_it_finds(self):
        proj = self.make_project(
            "env-init", {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                                           "project(envinit NONE)\n"})
        env = self.env()
        env["XML_CATALOG_FILES"] = "/somewhere/catalog"
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertIn('environment = ["XML_CATALOG_FILES"]',
                      (proj / "mud.toml").read_text(encoding="utf-8"))

    def test_init_leaves_cmake_pkg_config_modules_to_the_machine(self):
        if self.cmake_version() < (3, 31):
            self.skipTest("cmake_pkg_config needs CMake 3.31")
        pc = self.make_project("machine-pc", {
            "fakemod.pc": "Name: fakemod\nVersion: 1.2\nDescription: d\nCflags: -DFAKEMOD\n"})
        proj = self.make_project(
            "cpc",
            {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.31)\nproject(cpc NONE)\n"
                               "cmake_pkg_config(EXTRACT fakemod REQUIRED)\n"
                               "message(STATUS \"fakemod=${CMAKE_PKG_CONFIG_VERSION}\")\n"})
        env = self.env()
        env["PKG_CONFIG_PATH"] = str(pc)
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertIn('pkg-config-from-machine = ["fakemod"]',
                      (proj / "mud.toml").read_text(encoding="utf-8"))
        built = self.mud("-v", "build", cwd=proj, env=env)
        self.assertOk(built)
        self.assertIn("fakemod=1.2", built.err)
        # The copy of the machine's .pc file in .mud is one the next command takes.
        self.assertOk(self.mud("build", cwd=proj, env=env))
        self.assertOk(self.mud("status", cwd=proj, env=env))
