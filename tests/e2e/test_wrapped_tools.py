"""Programs a wrapped project looks up: docs/contracts/toolchain.md, "Search restrictions", and
docs/contracts/interception.md, "Allowlists" (the tools)."""

import json
import os
import shutil
import sys
import unittest
from pathlib import Path

from mudtest import MudTestCase


def _cmake(*lines):
    return "".join(line + "\n" for line in lines)


def _requests(proj):
    path = proj / ".mud" / "build" / "dev" / ".mud-hook" / "requests.jsonl"
    # The last line of a lookup is how it ended.
    lines = path.read_text(encoding="utf-8").splitlines()
    return {request["name"]: request for request in map(json.loads, lines)}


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
        self.isolate(proj)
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
        self.isolate(proj)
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
        self.isolate(proj)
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

    def test_a_dependency_gets_an_extra_tool_only_when_it_requires_it(self):
        # Documentation and binding tools would change a shared entry by machine, under one key.
        # patch is on nearly every machine; what is asked for optionally is not found all the same.
        self.lib_repo("ix-base")
        repo = self.tmp / "libs" / "ix-base"
        cmake = (repo / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("ix-base", {"CMakeLists.txt": cmake + _cmake(
            "",
            "find_package(Patch)",
            "if(Patch_FOUND)",
            '  message(FATAL_ERROR "found ${Patch_EXECUTABLE}")',
            "endif()",
            'option(IX_ICONS "Make the icons" OFF)',
            "if(IX_ICONS)",
            "  find_package(Icotool REQUIRED)",
            "endif()",
        )})
        self.registry({})

        def manifest(options):
            return (
                '[package]\nname = "extras"\nversion = "0.1.0"\n\n[dependencies]\n'
                f'ix-base = {{ git = "{repo.as_uri()}", rev = "{rev}"{options} }}\n'
            )

        proj = self.make_project(
            "extras",
            {
                "mud.toml": manifest(""),
                "src/main.cpp": '#include "ix_base.hpp"\nint main() { return ix_base_value() != 101; }\n',
            },
        )
        self.assertOk(self.mud("run", cwd=proj))
        if shutil.which("icotool"):
            self.skipTest("this machine has icotool")
        (proj / "mud.toml").write_text(manifest(", options = { IX_ICONS = true }"), encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        err, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`ix-base` needs `icotool`, which is not installed", err, msg=repr(res))
        # No line of the project's mud.toml opens a dependency's build to the machine.
        self.assertNotIn("from-machine", help_line, msg=repr(res))

    def test_a_declared_library_that_needs_a_tool_is_built_with_the_projects_settings(self):
        # On its own it requires a tool this machine lacks; the project switches that off.
        if shutil.which("icotool"):
            self.skipTest("this machine has icotool")
        url, _ = self.lib_repo("ix-base")
        cmake = (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("ix-base", {"CMakeLists.txt": cmake + _cmake(
            "",
            'option(IX_ICONS "Make the icons" ON)',
            "if(IX_ICONS)",
            "  find_package(Icotool REQUIRED)",
            "endif()",
        )})
        self.registry({})
        proj = self.make_project(
            "declared-tool",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(declaredtool CXX)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(ix-base GIT_REPOSITORY {url} GIT_TAG {rev})",
                    'set(IX_ICONS OFF CACHE BOOL "" FORCE)',
                    "FetchContent_MakeAvailable(ix-base)",
                    "add_executable(app main.cpp)",
                    "target_link_libraries(app PRIVATE ix-base)",
                ),
                "main.cpp": '#include "ix_base.hpp"\nint main() { return ix_base_value() != 101; }\n',
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("in the project's build (mud cannot build it on its own: it needs `icotool`)",
                      res.err, msg=repr(res))

    def test_a_missing_tool_and_a_missing_library_are_one_message(self):
        # The required tool is the error; the library is the Missing line before it, and the tool
        # is not said a second time in other words.
        self.registry({"zlib": {"version": "1.3.1", "git": "https://example.invalid/zlib",
                                "rev": "0" * 40, "find": ["ZLIB"]}})
        both = ("find_package(ZLIB)", "find_package(Icotool{})")
        for required, stop in ((" REQUIRED", ""), ("", 'message(FATAL_ERROR "ZLIB and Icotool")')):
            with self.subTest(required=required):
                proj = self.make_project(
                    "both" + required.strip().lower(),
                    {"CMakeLists.txt": _cmake(
                        "cmake_minimum_required(VERSION 3.20)", "project(both C)",
                        both[0], both[1].format(required), stop)},
                )
                self.isolate(proj)
                res = self.mud("build", cwd=proj)
                if _requests(proj)["Icotool"]["found"]:
                    self.skipTest("this machine has icotool")
                self.assertExit(res, 1)
                err, help_line = self.assertErrorFormat(res, require_help=True)
                missing = [line.strip() for line in res.err.splitlines()
                           if line.strip().startswith("Missing ")]
                self.assertEqual(missing[0], "Missing `ZLIB` (find_package, optional): mud add zlib",
                                 msg=repr(res))
                if required:
                    self.assertIn("needs `icotool`, which is not installed", err, msg=repr(res))
                    self.assertEqual(len(missing), 1, msg=repr(res))
                else:
                    self.assertIn('mud answered `ZLIB` "not found": mud add zlib', help_line,
                                  msg=repr(res))
                    self.assertEqual(len(missing), 2, msg=repr(res))
                    self.assertTrue(
                        missing[1].startswith("Missing `Icotool` (find_package, optional): "),
                        msg=repr(res))
                    self.assertNotIn("if this machine has it, add", missing[1], msg=repr(res))

    @unittest.skipUnless(sys.platform == "linux" and list(Path("/usr/include").glob("python3*/Python.h")),
                         "Linux with python3-dev: installed, and not found")
    def test_pythons_development_files_are_found_as_the_help_says(self):
        proj = self.make_project(
            "embeds",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.20)",
                    "project(embeds C)",
                    "find_package(Python REQUIRED COMPONENTS Interpreter Development)",
                    "add_executable(embeds main.c)",
                    "target_link_libraries(embeds PRIVATE Python::Python)",
                ),
                "main.c": "#include <Python.h>\nint main(void) { return Py_IsInitialized(); }\n",
            },
        )
        self.isolate(proj)
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        err, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("needs Python's development files, which an isolated build did not find", err)
        line = 'from-machine = ["Python"]'
        self.assertIn(f"add `{line}` under [cmake]", help_line)
        toml = proj / "mud.toml"
        text = toml.read_text(encoding="utf-8")
        self.assertEqual(text.count("[cmake]\n"), 1, msg=text)
        toml.write_text(text.replace("[cmake]\n", f"[cmake]\n{line}\n"), encoding="utf-8")
        self.assertOk(self.mud("run", cwd=proj))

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
        self.isolate(proj)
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
