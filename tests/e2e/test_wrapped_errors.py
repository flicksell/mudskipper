"""What wrapped mode detects and reports: docs/contracts/wrapped.md, "Checks before configuring"
and "The toolchain check"."""

import subprocess
import sys
import unittest

from mudtest import MudTestCase

TOP = "cmake_minimum_required(VERSION 3.20)\n"


class WrappedErrors(MudTestCase):
    def build(self, name, cmakelists, isolated=False):
        files = {"CMakeLists.txt": cmakelists, "main.cpp": "int main() {}\n"}
        if isolated: # written by hand: some of these projects are ones mud init refuses
            files["mud.toml"] = (f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                                 '[cmake]\nroot = "CMakeLists.txt"\n')
        proj = self.make_project(name, files)
        return proj, self.mud("build", cwd=proj)

    def test_own_toolchain_file_before_project(self):
        proj = self.project("wrapped/own-toolchain")
        self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            "error: `CMakeLists.txt:3` sets CMAKE_TOOLCHAIN_FILE before project(), which would "
            "replace mud's toolchain file",
        )
        self.assertIn("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)", help_line)
        # Found before anything was configured.
        self.assertFalse((proj / ".mud" / "build").exists())

    def test_guarded_toolchain_file_is_fine(self):
        proj = self.project("wrapped/own-toolchain")
        cmakelists = proj / "CMakeLists.txt"
        text = cmakelists.read_text(encoding="utf-8")
        cmakelists.write_text(
            text.replace("set(CMAKE_TOOLCHAIN_FILE", "if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)\n  set(CMAKE_TOOLCHAIN_FILE", 1)
            .replace("toolchain.cmake\")\n", "toolchain.cmake\")\nendif()\n", 1),
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=proj))

    def test_toolchain_file_replaced_from_an_included_file(self):
        proj = self.project("wrapped/own-toolchain")
        cmakelists = proj / "CMakeLists.txt"
        text = cmakelists.read_text(encoding="utf-8")
        cmakelists.write_text(
            text.replace(
                'set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/toolchain.cmake")',
                "include(cmake/indirect.cmake)",
            ),
            encoding="utf-8",
        )
        self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            f"error: the project replaced mud's toolchain file with `{proj.as_posix()}/cmake/toolchain.cmake`",
        )
        self.assertIn("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)", help_line)
        # Fixed, it builds: the report of the failed configure is not left behind.
        cmakelists.write_text(text.replace("set(CMAKE_TOOLCHAIN_FILE", "set(UNUSED"), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))

    def test_compiler_set_before_project(self):
        _, res = self.build("compiler", TOP + "set(CMAKE_CXX_COMPILER g++)\nproject(x CXX)\n",
                            isolated=True)
        self.assertExit(res, 2)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            "error: `CMakeLists.txt:2` sets CMAKE_CXX_COMPILER before project(), which would "
            "replace mud's compiler",
        )

    def test_no_project_call(self):
        _, res = self.build("no-project", TOP + "add_executable(x main.cpp)\n", isolated=True)
        self.assertExit(res, 2)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(message, "error: `CMakeLists.txt` has no project() call")

    def test_minimum_version_newer_than_muds_cmake(self):
        _, res = self.build("too-new", "cmake_minimum_required(VERSION 99.1...99.5)\nproject(x CXX)\n")
        self.assertExit(res, 1)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertRegex(
            message, r"^error: `CMakeLists\.txt` requires CMake 99\.1 or newer, and mud's CMake is \d+\.\d+"
        )
        self.assertIn("MUD_CMAKE", help_line)

    def test_an_old_minimum_version_still_configures(self):
        proj, res = self.build(
            "old-minimum",
            "cmake_minimum_required(VERSION 2.8)\nproject(old CXX)\nadd_executable(old main.cpp)\n",
        )
        self.assertOk(res)

    def test_a_failed_configure_of_the_project_is_reported(self):
        _, res = self.build("broken", TOP + 'project(x CXX)\nmessage(FATAL_ERROR "broken on purpose")\n')
        self.assertExit(res, 1)
        message, _ = self.assertErrorFormat(res)
        self.assertEqual(message, "error: configuring `broken` failed")
        self.assertIn("broken on purpose", res.err, msg=repr(res))

    def test_reserved_cmake_options_are_rejected(self):
        proj = self.make_project(
            "reserved-opt",
            {
                "mud.toml": (
                    '[package]\nname = "reserved-opt"\nversion = "0.1.0"\n\n'
                    "[cmake]\n"
                    'root = "CMakeLists.txt"\n'
                    'options = { CMAKE_TOOLCHAIN_FILE = "", '
                    'CMAKE_PROJECT_TOP_LEVEL_INCLUDES = "", '
                    'CMAKE_PREFIX_PATH = "/opt/homebrew" }\n'
                ),
                "CMakeLists.txt": TOP + "project(reserved_opt CXX)\nadd_executable(app main.cpp)\n",
                "main.cpp": "int main() {}\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertIn("is reserved", message)
        self.assertFalse((proj / ".mud" / "build").exists())

    def test_escape_before_project_is_rejected(self):
        cases = {
            "find-package": (TOP + "find_package(ZLIB REQUIRED)\nproject(x CXX)\n", "CMakeLists.txt:2", "find_package"),
            "find-library": (TOP + "find_library(Z z)\nproject(x CXX)\n", "CMakeLists.txt:2", "find_library"),
            "in-block": (
                TOP + "block()\n  set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES \"\")\nendblock()\nproject(x CXX)\n",
                "CMakeLists.txt:3",
                "CMAKE_PROJECT_TOP_LEVEL_INCLUDES",
            ),
            "after-if-false-project": (
                TOP + "if(FALSE)\n  project(fake CXX)\nendif()\nfind_path(INC stdio.h)\nproject(real CXX)\n",
                "CMakeLists.txt:5",
                "find_path",
            ),
            "fetchcontent-before-project": (
                TOP
                + "include(FetchContent)\n"
                + "FetchContent_Declare(foo GIT_REPOSITORY https://example.invalid/foo.git)\n"
                + "FetchContent_MakeAvailable(foo)\n"
                + "project(x CXX)\n",
                "CMakeLists.txt:4",
                "FetchContent_MakeAvailable",
            ),
            "clear-project-include": (
                TOP + 'set(CMAKE_PROJECT_INCLUDE "")\nproject(x CXX)\n',
                "CMakeLists.txt:2",
                "CMAKE_PROJECT_INCLUDE",
            ),
            "library-in-an-if": (
                TOP + "if(WITH_ZLIB)\n  find_package(ZLIB REQUIRED)\nendif()\nproject(x CXX)\n",
                "CMakeLists.txt:3",
                "find_package",
            ),
            "project-in-one-branch": (
                TOP + "if(A)\n  project(a CXX)\nelseif(B)\n  message(b)\nelse()\n  project(c CXX)\n"
                "endif()\nfind_package(ZLIB REQUIRED)\n",
                "CMakeLists.txt:9",
                "find_package",
            ),
            "clear-ignore-prefix": (
                TOP + 'set(CMAKE_IGNORE_PREFIX_PATH "")\nproject(x CXX)\n',
                "CMakeLists.txt:2",
                "CMAKE_IGNORE_PREFIX_PATH",
            ),
        }
        for label, (cmakelists, loc, token) in cases.items():
            with self.subTest(case=label):
                proj, res = self.build(f"escape-{label}", cmakelists, isolated=True)
                self.assertExit(res, 2)
                message, _ = self.assertErrorFormat(res, require_help=True)
                self.assertIn(loc, message, msg=repr(res))
                self.assertIn(token, message, msg=repr(res))
                self.assertFalse((proj / ".mud" / "build").exists())

    def test_a_tool_looked_up_before_project_is_fine(self):
        # upx: find_package(Git) in an if, before project().
        proj = self.project("wrapped/upx-shape")
        subprocess.run(["git", "init", "--quiet"], cwd=proj, check=True)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("upx-shape", res.out)

    def test_an_optional_lookup_before_project_is_not_found_there_and_answered_after(self):
        # OpenRCT2: find_package(CCache) in an if that is on by default, before project(). A
        # compiler cache is a tool; the optional lookup of alpha is not found before project()
        # and is answered from the store after it.
        url, _ = self.lib_repo("alpha")
        proj = self.project("wrapped/openrct2-shape")
        (proj / "mud.toml").write_text(
            '[package]\nname = "openrct2-shape"\nversion = "0.1.0"\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\n\n'
            f'[dependencies]\nalpha = {{ git = "{url}", tag = "v1" }}\n',
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "alpha_value() = 11\n", msg=repr(res))
        self.assertIn(
            "warning: `CMakeLists.txt:17` looks `alpha` up before project(), where mud cannot "
            "answer it: there it is not found",
            res.err,
            msg=repr(res),
        )
        self.assertNotIn("CCache", res.err, msg=repr(res))

        # Without the optional lookup the variable is gone from the cache, and nothing is said.
        cmakelists = proj / "CMakeLists.txt"
        text = cmakelists.read_text(encoding="utf-8")
        cmakelists.write_text(text.replace("find_package(alpha CONFIG QUIET)", ""), encoding="utf-8")
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("warning", again.err, msg=repr(again))
        cache = (proj / ".mud" / "build" / "dev" / "CMakeCache.txt").read_text(encoding="utf-8")
        self.assertNotIn("CMAKE_DISABLE_FIND_PACKAGE_alpha", cache)

    def test_a_module_path_handed_to_an_external_project_keeps_the_projects_folder(self):
        # ioquake3 passes -DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH} to an ExternalProject, which
        # takes only the list's first folder: mud's own folder of Find modules goes last.
        proj = self.project("wrapped/ioquake3-shape")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("ioquake3-shape", res.out)

    def test_a_module_path_set_to_one_folder_stays_that_folder(self):
        # stlink sets CMAKE_MODULE_PATH to one folder and includes a file by its value.
        proj = self.project("wrapped/stlink-shape")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "stlink-shape 1.8.0\n", msg=repr(res))

    def test_project_called_only_in_the_branches_of_an_if(self):
        # SkyEmu: project() in each branch of an if/else, lookups after it.
        proj = self.project("wrapped/skyemu-shape")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("skyemu-shape", res.out)

    def test_hook_disabled_from_an_included_file_fails_configure(self):
        proj = self.make_project(
            "disable-hook",
            {
                "CMakeLists.txt": (
                    TOP
                    + "include(cmake/disable_hook.cmake)\n"
                    + "project(disable_hook CXX)\n"
                    + "add_executable(app main.cpp)\n"
                ),
                "cmake/disable_hook.cmake": 'set(CMAKE_PROJECT_TOP_LEVEL_INCLUDES "")\n',
                "main.cpp": "int main() {}\n",
            },
        )
        self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("hook", message, msg=repr(res))
        self.assertIn("CMAKE_PROJECT_TOP_LEVEL_INCLUDES", help_line, msg=repr(res))

    def test_reconfigure_during_build_reports_toolchain_error_with_exit_2(self):
        proj = self.make_project(
            "reconf-tc",
            {
                "CMakeLists.txt": (
                    TOP
                    + "include(cmake/early.cmake)\n"
                    + "project(reconf_tc CXX)\n"
                    + "add_executable(app main.cpp)\n"
                ),
                "cmake/early.cmake": "# initially empty\n",
                "cmake/fake-tc.cmake": "# decoy toolchain\n",
                "main.cpp": "int main() {}\n",
            },
        )
        self.isolate(proj)
        self.assertOk(self.mud("build", cwd=proj))

        # Editing the included file triggers a Ninja reconfigure during `mud build`.
        (proj / "cmake" / "early.cmake").write_text(
            'set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/fake-tc.cmake")\n',
            encoding="utf-8",
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            f"error: the project replaced mud's toolchain file with `{proj.as_posix()}/cmake/fake-tc.cmake`",
        )
        self.assertIn("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)", help_line)

        # Fixing early.cmake and failing compilation must not report the stale error file.
        (proj / "cmake" / "early.cmake").write_text("# clean again\n", encoding="utf-8")
        (proj / "main.cpp").write_text("int main() { syntax error; }\n", encoding="utf-8")
        compile_fail = self.mud("build", cwd=proj)
        self.assertExit(compile_fail, 1)
        message, _ = self.assertErrorFormat(compile_fail)
        self.assertEqual(message, "error: building `reconf-tc` failed")

    @unittest.skipIf(sys.platform == "win32", "the old cmake stand-in is a shell script")
    def test_changing_mud_cmake_reruns_minimum_version_check(self):
        proj, res = self.build(
            "cmake-switch",
            "cmake_minimum_required(VERSION 3.20)\nproject(x CXX)\nadd_executable(x main.cpp)\n",
        )
        self.assertOk(res)

        old_cmake = self.tmp / "old-cmake"
        old_cmake.write_text("#!/bin/sh\necho 'cmake version 3.10.0'\n", encoding="utf-8")
        old_cmake.chmod(0o755)
        env = self.env()
        env["MUD_CMAKE"] = str(old_cmake)
        switched = self.mud("build", cwd=proj, env=env)
        self.assertExit(switched, 1)
        message, help_line = self.assertErrorFormat(switched, require_help=True)
        self.assertEqual(
            message,
            "error: `CMakeLists.txt` requires CMake 3.20 or newer, and mud's CMake is 3.10.0",
        )
        self.assertIn("MUD_CMAKE", help_line)
