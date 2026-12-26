"""Wrapped mode without a manifest: docs/contracts/wrapped.md, stage 1 of adoption."""

import json
import shutil
import sys
import unittest

from mudtest import MudTestCase


class WrappedNoManifest(MudTestCase):
    def test_build_run_clean_a_plain_cmake_project(self):
        proj = self.project("wrapped/plain-exe")
        before = self.project_entries(proj)

        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn("Configuring plain-exe (dev)", res.err, msg=repr(res))
        self.assertIn("Finished dev", res.err, msg=repr(res))
        self.assertTrue((proj / ".mud" / "build" / "dev" / "build.ninja").is_file())
        self.assertIn(", no library from this machine\n", res.err, msg=repr(res))
        self.assertFalse((proj / ".mud" / "gen" / "CMakeLists.txt").exists())
        commands = json.loads((proj / ".mud" / "build" / "dev" / "compile_commands.json")
                              .read_text(encoding="utf-8"))
        self.assertTrue(any(entry["file"].endswith("main.cpp") for entry in commands))
        # Nothing appears outside .mud/, which git is told to leave alone.
        self.assertEqual(self.project_entries(proj), before)
        self.assertEqual((proj / ".mud" / ".gitignore").read_text(encoding="utf-8"), "*\n")

        # Configured from the project's own folder, with no toolchain file of mud's.
        cache = (proj / ".mud" / "build" / "dev" / "CMakeCache.txt").read_text(encoding="utf-8")
        self.assertNotIn("CMAKE_TOOLCHAIN_FILE", cache)
        self.assertNotIn("CMAKE_PROJECT_INCLUDE", cache)
        self.assertIn(f"CMAKE_HOME_DIRECTORY:INTERNAL={proj.as_posix()}", cache)

        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))

        run = self.mud("run", "--", "a", "b c", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "Hello from plain a b c\n", msg=repr(run))
        self.assertIn("Running .mud/build/dev/plain", run.err, msg=repr(run))

        test = self.mud("test", cwd=proj)
        self.assertOk(test)
        self.assertIn("Testing no tests", test.err, msg=repr(test))

        clean = self.mud("clean", cwd=proj)
        self.assertOk(clean)
        self.assertFalse((proj / "compile_commands.json").exists())
        self.assertFalse((proj / ".mud" / "build").exists())
        self.assertEqual(self.project_entries(proj), before)

    def test_release_profile_and_dash_c(self):
        proj = self.project("wrapped/plain-exe")
        res = self.mud("-C", proj, "run", "--release")
        self.assertOk(res)
        self.assertEqual(res.out, "Hello from plain\n", msg=repr(res))
        self.assertTrue((proj / ".mud" / "build" / "release" / "build.ninja").is_file())

    def test_a_change_to_the_cmake_files_is_picked_up(self):
        proj = self.project("wrapped/plain-exe")
        self.assertOk(self.mud("build", cwd=proj))
        (proj / "main.cpp").write_text(
            '#include <cstdio>\nint main() { std::printf("changed %d\\n", VALUE); }\n',
            encoding="utf-8",
        )
        cmakelists = proj / "CMakeLists.txt"
        cmakelists.write_text(
            cmakelists.read_text(encoding="utf-8")
            + "target_compile_definitions(plain PRIVATE VALUE=7)\n",
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "changed 7\n", msg=repr(res))

    def test_library_executables_and_ctest_tests_in_subdirectories(self):
        proj = self.project("wrapped/lib-exe-tests")

        several = self.mud("run", cwd=proj)
        self.assertExit(several, 2)
        _, help_line = self.assertErrorFormat(several, require_help=True)
        self.assertIn("several executables", several.err, msg=repr(several))
        # The test program is not offered.
        self.assertIn("app, tool", help_line, msg=repr(several))
        self.assertNotIn("calc_test", help_line, msg=repr(several))

        by_target = self.mud("run", "--bin", "app", cwd=proj)
        self.assertOk(by_target)
        self.assertEqual(by_target.out, "app: 2 + 3 = 5\n", msg=repr(by_target))

        by_file = self.mud("run", "--bin", "calc-tool", cwd=proj)
        self.assertOk(by_file)
        self.assertEqual(by_file.out, "tool: 4 + 5 = 9\n", msg=repr(by_file))

        unknown = self.mud("run", "--bin", "nope", cwd=proj)
        self.assertExit(unknown, 2)
        _, help_line = self.assertErrorFormat(unknown, require_help=True)
        self.assertIn("no executable named `nope`", unknown.err, msg=repr(unknown))
        # Every executable may be named, the test program included.
        self.assertIn("app, calc_test, tool", help_line, msg=repr(unknown))
        test_program = self.mud("run", "--bin", "calc_test", "--", "adds", cwd=proj)
        self.assertOk(test_program)

        test = self.mud("test", cwd=proj)
        self.assertOk(test)
        self.assertIn("Testing 3 tests", test.err, msg=repr(test))
        self.assertIn("100% tests passed", test.out, msg=repr(test))

        # The project's test runs in the folder its add_test gives: the project root.
        (proj / "fail.txt").write_text("", encoding="utf-8")
        failing = self.mud("test", cwd=proj)
        self.assertExit(failing, 1)
        self.assertIn("fail.txt is here", failing.out, msg=repr(failing))

        selected = self.mud("test", "adds", "adds negative", cwd=proj)
        self.assertOk(selected)
        self.assertIn("Testing 2 tests", selected.err, msg=repr(selected))
        self.assertNotIn("checks", selected.out, msg=repr(selected))

        unknown_test = self.mud("test", "add", cwd=proj)
        self.assertExit(unknown_test, 2)
        _, help_line = self.assertErrorFormat(unknown_test, require_help=True)
        self.assertIn("no test named `add`", unknown_test.err, msg=repr(unknown_test))
        self.assertIn("adds, adds negative, checks", help_line, msg=repr(unknown_test))

    def test_only_the_starting_folder_counts_and_dependency_commands_need_a_manifest(self):
        proj = self.project("wrapped/lib-exe-tests")
        sub = self.mud("build", cwd=proj / "app")
        # app/ has its own CMakeLists.txt, which has no project() call.
        # Alone it is no project; what CMake says of it is what the user sees.
        self.assertFailed(sub)
        self.isolate(proj / "app")
        sub = self.mud("build", cwd=proj / "app")
        self.assertExit(sub, 2)
        self.assertIn("`CMakeLists.txt` has no project() call", sub.err, msg=repr(sub))

        nothing = self.mud("build", cwd=proj / "lib" / "src")
        self.assertExit(nothing, 2)
        self.assertIn("no mud.toml found", nothing.err, msg=repr(nothing))
        self.assertIn("mud new", nothing.err, msg=repr(nothing))
        self.assertIn("CMakeLists.txt", nothing.err, msg=repr(nothing))

        for command in (("remove", "fmt"), ("update",)):
            res = self.mud(*command, cwd=proj)
            self.assertExit(res, 2)
            self.assertIn("no mud.toml found", res.err, msg=repr(res))

    def test_no_executable_to_run(self):
        proj = self.make_project(
            "only-lib",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(only_lib CXX)\n"
                "add_library(only_lib lib.cpp)\n",
                "lib.cpp": "int f() { return 1; }\n",
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("no executable to run", res.err, msg=repr(res))

    def test_an_executable_left_out_of_all_is_built_when_run(self):
        proj = self.make_project(
            "excluded",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(excluded CXX)\n"
                "add_executable(extra EXCLUDE_FROM_ALL main.cpp)\n",
                "main.cpp": '#include <cstdio>\nint main() { std::puts("extra"); }\n',
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse((proj / ".mud" / "build" / "dev" / "extra").exists())
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "extra\n", msg=repr(res))

        # Editing the EXCLUDE_FROM_ALL executable's source rebuilds it before running.
        (proj / "main.cpp").write_text(
            '#include <cstdio>\nint main() { std::puts("extra-v2"); }\n', encoding="utf-8"
        )
        updated = self.mud("run", "-j", "2", "-v", "--bin", "extra", cwd=proj)
        self.assertOk(updated)
        self.assertEqual(updated.out, "extra-v2\n", msg=repr(updated))
        self.assertIn("-j 2", updated.err, msg=repr(updated))
        self.assertRegex(updated.err, r"(?m)ninja\S* -j 2 -v extra$", msg=repr(updated))

    def test_reconfigure_during_build_refreshes_compile_commands(self):
        proj = self.make_project(
            "reconf-cc",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(reconf_cc CXX)\n"
                    "add_executable(app main.cpp)\n"
                    "include(extra.cmake)\n"
                ),
                "extra.cmake": "target_compile_definitions(app PRIVATE EXTRA_VAL=1)\n",
                "main.cpp": "int main() { return EXTRA_VAL - 1; }\n",
            },
        )
        self.isolate(proj)
        self.assertOk(self.mud("build", cwd=proj))
        commands = json.loads((proj / "compile_commands.json").read_text(encoding="utf-8"))
        self.assertTrue(any("EXTRA_VAL=1" in entry["command"] for entry in commands))

        # Editing extra.cmake (not CMakeLists.txt) causes Ninja to reconfigure during build.
        (proj / "extra.cmake").write_text(
            "target_compile_definitions(app PRIVATE EXTRA_VAL=2)\n", encoding="utf-8"
        )
        self.assertOk(self.mud("build", cwd=proj))
        commands = json.loads((proj / "compile_commands.json").read_text(encoding="utf-8"))
        self.assertTrue(
            any("EXTRA_VAL=2" in entry["command"] for entry in commands),
            msg=repr(commands),
        )

    def _command_of(self, proj, source):
        commands = json.loads((proj / "compile_commands.json").read_text(encoding="utf-8"))
        return next(entry["command"] for entry in commands if entry["file"].endswith(source))

    def test_a_project_that_forbids_writes_to_its_source_folder(self):
        # civetweb, upx: the hook's folder is inside the build folder, not the source folder.
        proj = self.make_project(
            "no-source-changes",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "set(CMAKE_DISABLE_SOURCE_CHANGES ON)\n"
                    "project(repro LANGUAGES C)\n"
                    "find_package(Threads)\n"
                    "add_executable(app main.c)\n"
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertTrue((proj / ".mud" / "build" / "dev" / ".mud-hook" / "requests.jsonl").is_file())
        self.assertFalse((proj / ".mud" / "hook").exists())

    @unittest.skipUnless(sys.platform == "darwin", "Objective-C is built with Apple's compilers")
    def test_objective_c_is_compiled_with_mud_compilers(self):
        # SkyEmu: project(... OBJC C) with PATH out of CMake's search.
        proj = self.make_project(
            "objc",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES OBJC OBJCXX C)\n"
                    "add_executable(app main.m)\n"
                    'target_link_libraries(app PRIVATE "-framework Foundation")\n'
                ),
                "main.m": (
                    "#import <Foundation/Foundation.h>\n"
                    "int main(void) {\n"
                    "  @autoreleasepool { printf(\"%lu\\n\", (unsigned long)[@\"objc\" length]); }\n"
                    "  return 0;\n"
                    "}\n"
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "4\n", msg=repr(res))

    @unittest.skipUnless(sys.platform == "darwin", "the macOS SDK provides curses")
    def test_curses_comes_from_the_sdk_on_macos(self):
        # textadept: find_package(Curses) is on the macOS system allowlist.
        proj = self.make_project(
            "curses",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES C)\n"
                    "find_package(Curses REQUIRED)\n"
                    "add_executable(app main.c)\n"
                    "target_include_directories(app PRIVATE ${CURSES_INCLUDE_DIRS})\n"
                    "target_link_libraries(app PRIVATE ${CURSES_LIBRARIES})\n"
                ),
                "main.c": (
                    "#include <curses.h>\n"
                    "#include <stdio.h>\n"
                    'int main(void) { puts(curses_version() != 0 ? "curses" : "none"); return 0; }\n'
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "curses\n", msg=repr(res))

    def test_pkg_config_is_found_and_sees_nothing_of_the_machine(self):
        # angband, timg: find_package(PkgConfig REQUIRED) works; the machine's .pc files do not.
        if sys.platform != "darwin" and not shutil.which("pkg-config", path="/usr/bin:/bin"):
            self.skipTest("no pkg-config in the build environment")
        decoy = self.tmp / "decoy-pc"
        decoy.mkdir()
        (decoy / "zlib.pc").write_text(
            "Name: zlib\nDescription: decoy\nVersion: 9.9.9\nLibs: -lz\n", encoding="utf-8"
        )
        proj = self.make_project(
            "pkgconfig",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES C)\n"
                    "find_package(PkgConfig REQUIRED)\n"
                    "pkg_check_modules(Z QUIET zlib)\n"
                    "if(Z_FOUND)\n"
                    '  message(FATAL_ERROR "pkg-config found the machine\'s zlib")\n'
                    "endif()\n"
                    "add_executable(app main.c)\n"
                ),
                "main.c": "int main(void) { return 0; }\n",
            },
        )
        env = self.env()
        env["PKG_CONFIG_PATH"] = str(decoy)
        env["PKG_CONFIG_LIBDIR"] = str(decoy)
        self.isolate(proj)
        res = self.mud("build", cwd=proj, env=env)
        self.assertOk(res)

    def test_the_project_keeps_its_own_cxx_standard(self):
        # jsonnet: no CMAKE_CXX_STANDARD default unless mud.toml names `cpp`.
        proj = self.make_project(
            "own-standard",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES CXX)\n"
                    "add_executable(app main.cpp)\n"
                ),
                "main.cpp": "int main() { return 0; }\n",
            },
        )
        self.isolate(proj)
        self.assertOk(self.mud("build", cwd=proj))
        self.assertNotIn("-std=", self._command_of(proj, "main.cpp"))
        self.assertNotIn("CMAKE_CXX_STANDARD", (proj / ".mud" / "toolchain" / "dev.cmake").read_text())

        (proj / "mud.toml").write_text(
            '[package]\nname = "own-standard"\nversion = "0.1.0"\ncpp = 17\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\n',
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertIn("++17", self._command_of(proj, "main.cpp"))

    def test_own_find_module_without_found_runs_once(self):
        # transmission: a Find module that defines a target and sets no <Name>_FOUND ran a second
        # time behind the provider and failed on its add_library.
        for required in ("", " REQUIRED"):
            with self.subTest(required=required):
                proj = self.make_project(
                    "own-find" + required.strip().lower(),
                    {
                        "cmake/FindFoo.cmake": (
                            'set_property(GLOBAL APPEND PROPERTY FOO_RUNS x)\n'
                            "add_library(foo::foo INTERFACE IMPORTED)\n"
                        ),
                        "cmake/FindBar.cmake": (
                            'set_property(GLOBAL APPEND PROPERTY BAR_RUNS x)\n'
                            "include(FindPackageHandleStandardArgs)\n"
                            "set(BAR_INCLUDE_DIR BAR_INCLUDE_DIR-NOTFOUND)\n"
                            "find_package_handle_standard_args(Bar REQUIRED_VARS BAR_INCLUDE_DIR)\n"
                        ),
                        "CMakeLists.txt": (
                            "cmake_minimum_required(VERSION 3.15)\n"
                            "project(repro LANGUAGES C)\n"
                            'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")\n'
                            f"find_package(Foo{required})\n"
                            "find_package(Bar QUIET)\n"
                            "get_property(foo GLOBAL PROPERTY FOO_RUNS)\n"
                            "get_property(bar GLOBAL PROPERTY BAR_RUNS)\n"
                            'if(NOT foo STREQUAL "x" OR NOT bar STREQUAL "x")\n'
                            '  message(FATAL_ERROR "Find modules ran ${foo} and ${bar}")\n'
                            "endif()\n"
                            # As without mud: what the modules set, and nothing more.
                            'if(DEFINED Foo_FOUND OR NOT "${Bar_FOUND}" STREQUAL "FALSE"\n'
                            "   OR NOT TARGET foo::foo)\n"
                            '  message(FATAL_ERROR "unexpected answer")\n'
                            "endif()\n"
                            # The project's module path, as the project set it.
                            'if(NOT CMAKE_MODULE_PATH STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/cmake")\n'
                            '  message(FATAL_ERROR "module path ${CMAKE_MODULE_PATH}")\n'
                            "endif()\n"
                            "add_executable(app main.c)\n"
                            "target_link_libraries(app PRIVATE foo::foo)\n"
                        ),
                        "main.c": "int main(void) { return 0; }\n",
                    },
                )
                self.assertOk(self.mud("build", cwd=proj))

    def test_a_find_module_told_to_take_the_projects_own_copy(self):
        # dolphin: its zlib, which it tells FindZLIB of, and its libspng, which looks zlib up.
        proj = self.make_project(
            "own-zlib",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(own_zlib C)\n"
                "find_package(ZLIB QUIET)\n"
                "if(ZLIB_FOUND)\n  message(FATAL_ERROR \"a zlib that is not the project's\")\nendif()\n"
                "add_subdirectory(zlib)\nadd_subdirectory(png)\n"
                "add_executable(app main.c)\ntarget_link_libraries(app PRIVATE png)\n",
                "zlib/CMakeLists.txt": "add_library(zlib STATIC zlib.c)\n"
                'target_include_directories(zlib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")\n'
                "add_library(ZLIB::ZLIB ALIAS zlib)\n"
                'set(ZLIB_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE STRING "zlib\'s headers")\n'
                'set(ZLIB_LIBRARY ZLIB::ZLIB CACHE STRING "zlib")\n',
                "zlib/zlib.h": '#define ZLIB_VERSION "1.3.1"\nint own(void);\n',
                "zlib/zlib.c": '#include "zlib.h"\nint own(void) { return 5; }\n',
                "png/CMakeLists.txt": "find_package(ZLIB 1.2 REQUIRED)\n"
                "add_library(png STATIC png.c)\ntarget_link_libraries(png PRIVATE ZLIB::ZLIB)\n",
                "png/png.c": "#include <zlib.h>\nint png(void) { return own(); }\n",
                "main.c": '#include <stdio.h>\nint png(void);\nint main(void) { printf("%d\\n", png()); return 0; }\n',
            },
        )
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "5\n", msg=repr(ran))

    def test_flex_and_bison_are_build_tools(self):
        # doxygen: find_package(FLEX) and find_package(BISON) find the system's programs.
        if not all(shutil.which(tool, path="/usr/bin") for tool in ("flex", "bison")):
            self.skipTest("no flex and bison under /usr/bin")
        proj = self.make_project(
            "flex-bison",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES C)\n"
                    "find_package(FLEX REQUIRED)\n"
                    "find_package(BISON REQUIRED)\n"
                    "FLEX_TARGET(lexer lexer.l ${CMAKE_CURRENT_BINARY_DIR}/lexer.c)\n"
                    "BISON_TARGET(parser parser.y ${CMAKE_CURRENT_BINARY_DIR}/parser.c)\n"
                    "add_executable(app main.c ${FLEX_lexer_OUTPUTS} ${BISON_parser_OUTPUTS})\n"
                ),
                "lexer.l": "%option noyywrap\n%option noinput\n%option nounput\n%%\n.|\\n ;\n%%\n",
                "parser.y": "%{\nint yylex(void);\nvoid yyerror(const char *s);\n%}\n%%\nstart: ;\n%%\n",
                "main.c": (
                    "#include <stdio.h>\n"
                    "int yyparse(void);\n"
                    "void yyerror(const char *s) { (void)s; }\n"
                    'int main(void) { puts(yyparse() == 0 ? "parsed" : "failed"); return 0; }\n'
                ),
            },
        )
        res = self.mud("run", cwd=proj, stdin="")
        self.assertOk(res)
        self.assertEqual(res.out, "parsed\n", msg=repr(res))

    @unittest.skipUnless(sys.platform == "darwin", "the macOS SDK's Accelerate provides BLAS")
    def test_blas_and_lapack_come_from_accelerate_on_macos(self):
        # llama.cpp: find_package(BLAS) is answered by the SDK, in the project and in a
        # dependency whose installed package links Accelerate, which the leak checks accept.
        url, _ = self.lib_repo("alpha", tag="v1")
        cmake = (self.tmp / "libs" / "alpha" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit(
            "alpha",
            {
                "CMakeLists.txt": cmake.replace(
                    "add_library(alpha::alpha ALIAS alpha)\n",
                    "add_library(alpha::alpha ALIAS alpha)\n"
                    "find_package(BLAS REQUIRED)\n"
                    "target_link_libraries(alpha PUBLIC ${BLAS_LIBRARIES})\n",
                )
            },
        )
        proj = self.make_project(
            "blas",
            {
                "mud.toml": (
                    '[package]\nname = "blas"\nversion = "0.1.0"\n\n'
                    '[cmake]\nroot = "CMakeLists.txt"\n\n'
                    f'[dependencies]\nalpha = {{ git = "{url}", rev = "{rev}" }}\n'
                ),
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(repro LANGUAGES C)\n"
                    "find_package(BLAS REQUIRED)\n"
                    "find_package(LAPACK REQUIRED)\n"
                    "find_package(alpha CONFIG REQUIRED)\n"
                    "add_executable(app main.c)\n"
                    "target_link_libraries(app PRIVATE alpha::alpha ${LAPACK_LIBRARIES})\n"
                ),
                "main.c": (
                    "#include <stdio.h>\n"
                    "double cblas_ddot(int n, const double *x, int incx, const double *y, int incy);\n"
                    "int main(void) {\n"
                    "  const double x[] = {1, 2, 3}, y[] = {4, 5, 6};\n"
                    '  printf("%g\\n", cblas_ddot(3, x, 1, y, 1));\n'
                    "  return 0;\n"
                    "}\n"
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "32\n", msg=repr(res))
