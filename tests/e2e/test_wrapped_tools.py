"""Programs a wrapped project looks up: docs/contracts/toolchain.md, "Search restrictions", and
docs/contracts/interception.md, "Allowlists" (the tools)."""

import json
import os
import shutil
import sys
import unittest

from mudtest import MudTestCase


def _cmake(*lines):
    return "".join(line + "\n" for line in lines)


def _requests(proj):
    path = proj / ".mud" / "build" / "dev" / ".mud-hook" / "requests.json"
    return {request["name"]: request for request in json.loads(path.read_text(encoding="utf-8"))}


class WrappedTools(MudTestCase):
    @unittest.skipUnless(sys.platform == "win32", "Windows: find_program and the user's PATH")
    def test_find_program_on_windows_searches_the_users_path_and_the_sdk(self):
        # azerothcore's FindGit.cmake and mumble's fxc: plain CMake finds both, from PATH and
        # from Visual Studio's environment. MSYS2's and Cygwin's folders stay out.
        tools = self.tmp / "tools"
        tools.mkdir()
        (tools / "mudprobe.exe").write_bytes(b"MZ")
        msys = self.tmp / "msys64" / "usr" / "bin"
        msys.mkdir(parents=True)
        (msys / "msys-2.0.dll").write_bytes(b"MZ")
        (msys / "mudmsys.exe").write_bytes(b"MZ")
        env = self.env()
        env["PATH"] = os.pathsep.join([str(msys), str(tools), env.get("PATH", "")])
        proj = self.make_project(
            "programs",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(programs C)",
                    "find_program(PROBE mudprobe)",
                    "find_program(MSYS_PROBE mudmsys)",
                    "foreach(tool fxc rc mt midl)",
                    "  find_program(SDK_${tool} ${tool})",
                    "  if(NOT SDK_${tool} MATCHES \"Windows Kits\")",
                    "    message(FATAL_ERROR \"${tool}: ${SDK_${tool}}\")",
                    "  endif()",
                    "endforeach()",
                    'if(NOT PROBE STREQUAL "' + (tools / "mudprobe.exe").as_posix() + '")',
                    '  message(FATAL_ERROR "mudprobe: ${PROBE}")',
                    "endif()",
                    "if(MSYS_PROBE)",
                    '  message(FATAL_ERROR "an MSYS2 program: ${MSYS_PROBE}")',
                    "endif()",
                    "add_executable(app main.c)",
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj, env=env)
        self.assertOk(res)
        # The toolchain file names no folder: the same text whatever PATH holds.
        toolchain = (proj / ".mud" / "toolchain" / "dev.cmake").read_text(encoding="utf-8")
        self.assertNotIn("mudprobe", toolchain)
        self.assertNotIn(str(tools), toolchain)
        self.assertIn("MUD_PROGRAM_PATH", toolchain)

    @unittest.skipUnless(sys.platform == "win32", "Windows: Git for Windows is on PATH")
    def test_a_projects_own_find_module_finds_git_on_windows(self):
        # azerothcore: find_program(GIT_EXECUTABLE NAMES git git.cmd HINTS ENV PATH) in its own
        # FindGit.cmake, for its revision header.
        if not shutil.which("git"):
            self.skipTest("no git on PATH")
        proj = self.make_project(
            "own-git",
            {
                "cmake/FindGit.cmake": _cmake(
                    "find_program(GIT_EXECUTABLE NAMES git git.cmd HINTS ENV PATH)",
                    "include(FindPackageHandleStandardArgs)",
                    "find_package_handle_standard_args(Git DEFAULT_MSG GIT_EXECUTABLE)",
                ),
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(owngit C)",
                    'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")',
                    "find_package(Git REQUIRED)",
                    "add_executable(app main.c)",
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))

    def test_a_projects_own_find_module_of_a_program_runs_and_names_it(self):
        # Dolphin's FindPowerShell.cmake: find_program and find_package_handle_standard_args.
        proj = self.make_project(
            "own-program",
            {
                "cmake/FindShell.cmake": _cmake(
                    "#[[ Finds a program. find_package(Unused) in a comment counts for nothing.",
                    "find_library(UNUSED unused) ]]",
                    "find_program(SHELL_EXE NAMES sh cmd) # find_library(X x)",
                    "include(FindPackageHandleStandardArgs)",
                    "find_package_handle_standard_args(Shell DEFAULT_MSG SHELL_EXE)",
                ),
                "cmake/FindMudNowhereTool.cmake": _cmake(
                    "find_program(NOWHERE_EXE NAMES mud-nowhere-tool)",
                    "include(FindPackageHandleStandardArgs)",
                    "find_package_handle_standard_args(MudNowhereTool DEFAULT_MSG NOWHERE_EXE)",
                ),
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(ownprogram C)",
                    'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")',
                    "find_package(Shell REQUIRED)",
                    "find_package(MudNowhereTool REQUIRED)",
                    "add_executable(app main.c)",
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        err, help_line = self.assertErrorFormat(res, require_help=True)
        # The program's own name, never "neither a dependency nor in the index".
        self.assertIn("`own-program` needs `mudnowheretool`, which is not installed", err,
                      msg=repr(res))
        self.assertNotIn("neither a dependency", res.err, msg=repr(res))
        requests = _requests(proj)
        self.assertEqual(requests["Shell"]["answer"], "tool", msg=repr(requests))
        self.assertTrue(requests["Shell"]["found"], msg=repr(requests))
        self.assertEqual(requests["MudNowhereTool"]["answer"], "tool", msg=repr(requests))
        self.assertFalse(requests["MudNowhereTool"]["found"], msg=repr(requests))

    def test_cmake_modules_that_find_programs_are_tools(self):
        # webview's Doxygen, Cataclysm-DDA's Gettext: answered from the machine's programs, not
        # refused as libraries. icotool is a program few machines have.
        proj = self.make_project(
            "tool-modules",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(toolmodules C)",
                    "find_package(Doxygen)",
                    "find_package(Gettext)",
                    "find_package(Wget)",
                    "find_package(Icotool REQUIRED)",
                    "add_executable(app main.c)",
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        requests = _requests(proj)
        for name in ("Doxygen", "Gettext", "Wget", "Icotool"):
            self.assertEqual(requests[name]["answer"], "tool", msg=f"{name}: {requests!r}")
        if requests["Icotool"]["found"]:
            self.assertOk(res)
            return
        self.assertExit(res, 1)
        err, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`tool-modules` needs `icotool`, which is not installed", err, msg=repr(res))
        if sys.platform == "win32":
            self.assertIn("winget search icotool", help_line, msg=repr(res))
        elif sys.platform == "darwin":
            self.assertIn("brew install icoutils", help_line, msg=repr(res))
            self.assertIn('`from-machine = ["Icotool"]`', help_line, msg=repr(res))

    def test_a_program_the_configure_does_not_find_is_named_with_its_install(self):
        # TDLib: find_program(GPERF_EXECUTABLE gperf), then its own error naming it.
        proj = self.make_project(
            "missing-program",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(missingprogram C)",
                    "find_program(GPERF_EXECUTABLE mud-nowhere-gperf)",
                    "if(NOT GPERF_EXECUTABLE)",
                    '  message(FATAL_ERROR "Could NOT find mud-nowhere-gperf")',
                    "endif()",
                ),
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        err, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn(
            "`GPERF_EXECUTABLE` (find_program of mud-nowhere-gperf, optional) found nothing",
            help_line, msg=repr(res))
        self.assertNotIn("if this machine has it, add", help_line, msg=repr(res))
        if sys.platform == "win32":
            # The search read PATH: only the install is left.
            self.assertIn("winget search mud-nowhere-gperf", help_line, msg=repr(res))
            self.assertNotIn("variables-from-machine", help_line, msg=repr(res))
        else:
            self.assertIn('`variables-from-machine = ["GPERF_EXECUTABLE"]`', help_line,
                          msg=repr(res))


if __name__ == "__main__":
    unittest.main()
