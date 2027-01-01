"""End-to-end tests of the step from a CMake project to none: `mud init --pure`, `mud build --pure`
and `mud compare`. docs/contracts/pure.md."""

import os
import shutil
import sys
import unittest

from mudtest import MudTestCase

WINDOWS = sys.platform == "win32"
SYSTEM = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")

KIT = """\
cmake_minimum_required(VERSION 3.20)
project(kit CXX)
file(WRITE "${CMAKE_BINARY_DIR}/widget.cpp" "int widget_value() { return 11; }\\n")
add_library(widget STATIC "${CMAKE_BINARY_DIR}/widget.cpp")
set_target_properties(widget PROPERTIES DEBUG_POSTFIX "" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/out")
"""
# The package of a library that no index knows.
KIT_CONFIG = """\
if(TARGET Kit::widget)
  return()
endif()
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
add_library(Kit::widget STATIC IMPORTED)
set_target_properties(Kit::widget PROPERTIES
  IMPORTED_LOCATION "${root}/lib/@file@" INTERFACE_INCLUDE_DIRECTORIES "${root}/include")
"""

# What larger projects do: libraries of object files, settings of single files, a header that the
# build makes, a test that is a script, a header in src/ that is called as one of the system's.
SHAPES = """\
cmake_minimum_required(VERSION 3.20)
project(shapes VERSION 0.31.2 LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
include(GenerateExportHeader)
add_compile_options($<$<CONFIG:Debug>:-DSHAPES_CHECKS>)
add_library(lexer OBJECT src/lexer.cc)
target_include_directories(lexer PRIVATE src)
add_library(core STATIC src/core.cc src/names.c)
target_include_directories(core PUBLIC ${CMAKE_CURRENT_BINARY_DIR})
target_compile_features(core PUBLIC cxx_std_17)
generate_export_header(core BASE_NAME ${PROJECT_NAME})
add_executable(shapes_exe src/main.cc src/word.cc)
set_target_properties(shapes_exe PROPERTIES OUTPUT_NAME shapes)
target_link_libraries(shapes_exe PRIVATE core lexer)
add_custom_command(OUTPUT gen/word.h
  COMMAND ${CMAKE_COMMAND} -E make_directory gen
  COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/src/word.txt gen/word.h
  DEPENDS src/word.txt VERBATIM)
set_source_files_properties(src/word.cc PROPERTIES
  OBJECT_DEPENDS ${PROJECT_BINARY_DIR}/gen/word.h COMPILE_DEFINITIONS WORD="word")
include(CTest)
if(BUILD_TESTING)
  add_executable(shapes_test src/core_test.cc)
  target_link_libraries(shapes_test PRIVATE core lexer)
  add_test(NAME ShapesTest COMMAND shapes_test)
  if(WIN32)
    target_sources(shapes_test PRIVATE src/win_test.cc)
  endif()
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME spec COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/spec.py
    --program "$<TARGET_FILE:shapes_exe>")
endif()
"""
SHAPES_FILES = {
    "src/lexer.cc": '#include "time.h"\nint lex() { return NOT_THE_SYSTEMS; }\n',
    "src/time.h": "#define NOT_THE_SYSTEMS 1\n",
    "src/core.cc": '#include <time.h>\n#ifdef NOT_THE_SYSTEMS\n#error src/time.h is no header of the system\n'
                   '#endif\n#include "shapes_export.h"\nSHAPES_EXPORT int core() { return time(nullptr) != 0; }\n',
    "src/names.c": "int names(void) { return 3; }\n",
    "src/main.cc": '#include <cstdio>\nint core();\nconst char* word();\nint main() { std::puts(word()); return core() - 1; }\n',
    "src/word.cc": '#include "gen/word.h"\nconst char* word() { return WORD WORD_MORE; }\n',
    "src/word.txt": '#define WORD_MORE "s"\n',
    "src/core_test.cc": "int core();\nint main() { return core() - 1; }\n",
    "src/win_test.cc": "int win_test() { return 0; }\n",
    "spec.py": "import subprocess, sys\nout = subprocess.run([sys.argv[2]], capture_output=True, text=True).stdout\n"
               "sys.exit(0 if out.strip() == 'words' else 1)\n",
}
# What a person writes in place of the custom command.
WORD_COMMAND = """
set(word "${CMAKE_CURRENT_BINARY_DIR}/gen/word.h")
add_custom_command(OUTPUT "${word}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gen"
  COMMAND "${CMAKE_COMMAND}" -E copy "${MUD_PROJECT_DIR}/src/word.txt" "${word}"
  DEPENDS "${MUD_PROJECT_DIR}/src/word.txt" VERBATIM)
target_sources(bin_shapes PRIVATE "${word}")
"""


class Pure(MudTestCase):
    def setUp(self):
        super().setUp()
        url, rev = self.lib_repo("basic-leaf")
        self.leaf = url
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}})
        self.machine = None

    def env(self):
        env = super().env()
        if getattr(self, "machine", None):
            env["CMAKE_PREFIX_PATH"] = str(self.machine)
        return env

    def viewer(self):
        """The fixture, with Kit on the machine and basic-leaf moved to mud."""
        maker = self.make_project("maker", {"CMakeLists.txt": KIT})
        self.assertOk(self.mud("build", cwd=maker))
        file = next((maker / "out").iterdir())
        machine = self.make_project("machine", {
            "include/widget.hpp": "#pragma once\nint widget_value();\n",
            "lib/cmake/Kit/KitConfig.cmake": KIT_CONFIG.replace("@file@", file.name)})
        shutil.copy(file, machine / "lib")
        self.machine = machine
        project = self.project("pure").rename(self.tmp / "viewer")
        self.assertOk(self.mud("add", "basic-leaf", cwd=project))
        return project

    def compared(self, project, code, *flags):
        result = self.mud("compare", *flags, cwd=project)
        self.assertExit(result, code)
        return result.out.splitlines()

    def same(self, project, *flags):
        lines = self.compared(project, 0, *flags)
        self.assertEqual(len(lines), 1, msg=lines)
        profile = "release" if flags else "dev"
        self.assertTrue(lines[0].startswith(f"No difference in the {profile} build on {SYSTEM}: "), msg=lines)
        return lines[0]

    # --- From start to end --------------------------------------------------------------------

    def test_from_cmake_files_to_none(self):
        project = self.viewer()
        self.assertOk(self.mud("build", cwd=project))
        before = {path: path.read_bytes() for path in project.rglob("*")
                  if path.is_file() and ".mud" not in path.parts}
        made = self.mud("init", "--pure", cwd=project)
        self.assertOk(made)
        self.assertIn("mud.pure.toml: a library, 1 program, 2 tests, 1 more dependency\n", made.err)
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        here = {"windows": ('[lib.windows]\nsources = ["src/pipe_win32.cpp"]\ndefines = ["NOMINMAX"]\nlinks = ["ws2_32"]\n'),
                "other": '[lib.unix]\nsources = ["src/pipe_posix.cpp"]\n\n[lib.windows]\n'
                         "# Read in CMakeLists.txt:17, CMakeLists.txt:18 and CMakeLists.txt:19: this system could not check it.\n"
                         'sources = ["src/pipe_win32.cpp"]\ndefines = ["NOMINMAX"]\nlinks = ["ws2_32"]\n'}
        for part in ('name = "viewer"\nversion = "1.2.0"\ncpp = 17\n',
                     'sources = ["src/*.cpp"]\ninclude = ["include"]\ndefines = ["IMAGE_MAX=64"]\n',
                     '[[bin]]\nname = "viewer"\nmain = "apps/viewer.cpp"\ninclude = ["third_party/stb"]\ndefines = ["TITLE=\\"a viewer\\"", "USE_SSL"]\n',
                     '[[test]]\nname = "imagetest"\nmain = "checks/image_test.cpp"\n',
                     '[[test]]\nname = "smoke"\nscript = ["{bin.viewer}", "--check", "viewer.cpp"]\nfolder = "apps"\n',
                     'basic-leaf = "1.0.0"\n',
                     'kit = { from-machine = true, find = ["Kit"], targets = ["Kit::widget"] }\n'):
            self.assertIn(part, manifest)
        if not WINDOWS:
            self.assertIn(here["other"], manifest)
        script = (project / "build.pure.cmake").read_text(encoding="utf-8")
        for part in ('configure_file("${MUD_PROJECT_DIR}/src/version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/version.h")',
                     '"$<$<CONFIG:Debug>:IMAGE_CHECKS>"',
                     "# VIEWER_TRACE is OFF  (CMakeLists.txt:5)\n",
                     "# install(FILES README.txt DESTINATION share/viewer)\n"):
            self.assertIn(part, script)

        # One of the two tests has a program of its own, which is counted as a test alone.
        self.assertRegex(self.same(project), r": 1 program, \d+ source files, 2 tests$")
        self.same(project, "--release")
        tested = self.mud("test", "--pure", cwd=project)
        self.assertOk(tested)
        self.assertIn("2 tests", tested.err)
        ran = self.mud("run", "--pure", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, "a viewer 1.2 ssl stb 181\n")

        # The CMake build is as it was, and so is every file.
        self.assertEqual(before, {path: path.read_bytes() for path in before})
        again = self.mud("run", "--bin", "viewer", cwd=project)
        self.assertOk(again)
        self.assertEqual(again.out, ran.out)

        # The last step, which is the user's.
        (project / "mud.pure.toml").replace(project / "mud.toml")
        (project / "build.pure.cmake").replace(project / "build.cmake")
        (project / "CMakeLists.txt").unlink()
        done = self.mud("test", cwd=project)
        self.assertOk(done)
        self.assertIn("2 tests", done.err)
        self.assertEqual(self.mud("run", cwd=project).out, ran.out)

    def test_the_comparison_names_what_is_missing(self):
        project = self.viewer()
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = project / "mud.pure.toml"
        text = manifest.read_text(encoding="utf-8")
        manifest.write_text(text.replace(', "USE_SSL"', "").replace("cpp = 17", "cpp = 20")
                            .replace("IMAGE_MAX=64", "IMAGE_MAX=32")
                            .replace('include = ["third_party/stb"]\n', "")
                            .replace('"viewer.cpp"]\nfolder = "apps"\n', '"apps/viewer.cpp"]\n'), encoding="utf-8")
        script = project / "build.pure.cmake"
        lines = script.read_text(encoding="utf-8").splitlines(keepends=True)
        script.write_text("".join(line for line in lines if "IMAGE_BUILD" not in line)
                          .replace('set(PROJECT_VERSION "1.2")', ""),
                          encoding="utf-8")
        self.assertEqual(self.compared(project, 1), [
            "`image`, `image_test` and `viewer`: C++17 in the CMake build, C++20 in the mud.pure.toml build",
            "`image`: the CMake build defines `IMAGE_BUILD`, the mud.pure.toml build does not",
            "`image`, `image_test` and `viewer`: the CMake build defines `IMAGE_MAX=64`, the mud.pure.toml build `IMAGE_MAX=32`",
            "`viewer`: the CMake build defines `USE_SSL`, the mud.pure.toml build does not",
            "`viewer`: the CMake build has the include folder `third_party/stb/`, the mud.pure.toml build does not",
            'the generated header `version.h` differs: `#define VIEWER_VERSION "1.2"` in the CMake build, '
            '`#define VIEWER_VERSION "1.2.0"` in the mud.pure.toml build',
            "the test `smoke` starts in `apps/` in the CMake build, in the project's folder in the mud.pure.toml build",
            f"7 differences in the dev build on {SYSTEM}"])
        # An edit of either side counts at once.
        manifest.write_text(text, encoding="utf-8")
        with open(project / "CMakeLists.txt", "a", encoding="utf-8") as cmake:
            cmake.write("target_compile_definitions(viewer PRIVATE LATE)\n")
        self.assertIn("`viewer`: the CMake build defines `LATE`, the mud.pure.toml build does not", self.compared(project, 1))

    def test_what_larger_projects_do(self):
        project = self.make_project("shapes", {"CMakeLists.txt": SHAPES, **SHAPES_FILES})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        self.assertIn('name = "shapes"\nmain = "src/main.cc"\n', manifest)
        self.assertIn('options = { CMAKE_CXX_VISIBILITY_PRESET = "hidden" }\n', manifest)
        if not WINDOWS:
            self.assertIn('[test.windows]\n# Read in CMakeLists.txt:28: this system could not check it.\n'
                          'sources = ["src/win_test.cc"]\n', manifest)
        # The one thing that is left to the user.
        self.assertEqual(self.compared(project, 1)[0],
                         "the CMake build generates the header `word.h`, the mud.pure.toml build does not")
        script = project / "build.pure.cmake"
        self.assertIn("# word.h, a header: make it here.\n", script.read_text(encoding="utf-8"))
        with open(script, "a", encoding="utf-8") as file:
            file.write(WORD_COMMAND)
        self.same(project)
        self.same(project, "--release")
        self.assertOk(self.mud("test", "--pure", cwd=project))
        self.same(project)  # with what the build made there

    def test_a_test_that_is_called_by_its_path_in_the_build_folder(self):
        """`COMMAND ./sums` is the program that add_executable(sums) makes there."""
        project = self.make_project("sums", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(sums LANGUAGES CXX)\nenable_testing()\n"
                              + ("" if WINDOWS else "set(CMAKE_CXX_FLAGS \"${CMAKE_CXX_FLAGS} -fvisibility=hidden\")\n")
                              + "add_library(add STATIC add.cpp)\nadd_subdirectory(tests)\n",
            "add.cpp": "int add(int a, int b) { return a + b; }\n",
            "tests/CMakeLists.txt": "add_executable(sums sums.cpp)\ntarget_link_libraries(sums PRIVATE add)\n"
                                    "add_test(NAME sums COMMAND ./sums)\n",
            "tests/sums.cpp": "int add(int, int);\nint main() { return add(1, 2) - 3; }\n"})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        self.assertIn('[[test]]\nname = "sums"\nmain = "tests/sums.cpp"\n', manifest)
        self.assertNotIn("[[bin]]", manifest)
        # A flag of CMAKE_CXX_FLAGS, which CMake gives the linker as well. It says nothing there.
        self.assertFalse((project / "build.pure.cmake").exists() and
                         "target_link_options" in (project / "build.pure.cmake").read_text(encoding="utf-8"))
        self.same(project)
        self.assertOk(self.mud("test", "--pure", cwd=project))

    def test_a_draft_takes_in_what_the_cmake_files_leave_out_and_no_more(self):
        """A file in src/ that nothing compiles is no library, `.` is the folder, and the profile is mud's."""
        project = self.make_project("drafts", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(drafts LANGUAGES CXX)\n"
                              "if(NOT CMAKE_BUILD_TYPE)\n  set(CMAKE_BUILD_TYPE Custom)\nendif()\n"
                              "configure_file(kind.h.in kind.h)\nadd_subdirectory(src)\n"
                              "target_include_directories(drafts PRIVATE ${CMAKE_CURRENT_BINARY_DIR})\n",
            "kind.h.in": '#define KIND "@CMAKE_BUILD_TYPE@"\n',
            "src/CMakeLists.txt": "add_executable(drafts main.cpp)\ntarget_include_directories(drafts PRIVATE ../tools/.)\n",
            "src/main.cpp": '#include <tool.h>\n#include "kind.h"\nint main() { return TOOL + sizeof(KIND) == 0; }\n',
            "src/console.cpp": "#include <no_such_console.h>\n",
            "tools/tool.h": "#define TOOL 1\n"})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        self.assertIn("[lib]\n# Nothing compiles the other files in src/ here.\nsources = []\n", manifest)
        self.assertIn('include = ["tools"]\n', manifest)
        self.assertNotIn("CMAKE_BUILD_TYPE", (project / "build.pure.cmake").read_text(encoding="utf-8"))
        self.same(project)
        self.same(project, "--release")
        self.assertOk(self.mud("build", "--pure", cwd=project))

    @unittest.skipUnless(sys.platform == "darwin", "frameworks are Apple's")
    def test_a_framework_that_is_named_in_cmakes_newer_way(self):
        project = self.make_project("sky", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(sky LANGUAGES CXX)\n"
                              "add_library(air OBJECT air.cpp)\n"
                              "target_link_libraries(air PUBLIC $<LINK_LIBRARY:FRAMEWORK,CoreFoundation>)\n"
                              "add_executable(sky main.cpp)\ntarget_link_libraries(sky PRIVATE air)\n",
            "air.cpp": "#include <CoreFoundation/CoreFoundation.h>\n"
                       "double now() { return CFAbsoluteTimeGetCurrent(); }\n",
            "main.cpp": "double now();\nint main() { return now() > 0 ? 0 : 1; }\n"})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        self.assertIn('links = ["-framework CoreFoundation"]\n', (project / "mud.pure.toml").read_text(encoding="utf-8"))
        self.same(project)
        self.assertOk(self.mud("run", "--pure", cwd=project))

    def test_a_header_made_at_the_top_of_the_build_folder_is_one(self):
        """Ninja's file names it twice, the second time with the path of the folder."""
        project = self.make_project("planets", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(planets LANGUAGES CXX)\n"
                              "add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/planets.inc\n"
                              "  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/planets.txt\n"
                              "    ${CMAKE_CURRENT_BINARY_DIR}/planets.inc DEPENDS planets.txt)\n"
                              "add_executable(planets main.cpp ${CMAKE_CURRENT_BINARY_DIR}/planets.inc)\n"
                              "target_include_directories(planets PRIVATE ${CMAKE_CURRENT_BINARY_DIR})\n",
            "planets.txt": "4\n", "main.cpp": 'int main() {\n  return 4 -\n#include "planets.inc"\n  ;\n}\n'})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        self.assertNotIn("workdir", (project / "build.pure.cmake").read_text(encoding="utf-8"))
        self.assertEqual(self.compared(project, 1)[0],
                         "the CMake build generates the header `planets.inc`, the mud.pure.toml build does not")

    def test_a_library_of_the_machine_keeps_the_name_of_its_file(self):
        if self.cmake_version() < (4, 1):
            self.skipTest("an older CMake does not log its find commands")
        sdk = self.tmp / "sdk"
        sdk.mkdir()
        (sdk / ("TernKit-1.2.lib" if WINDOWS else "libTernKit-1.2.a")).write_bytes(b"!<arch>\n")
        project = self.make_project("app", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\n"
                              f'find_library(TERNKIT_LIBRARY NAMES TernKit-1.2 PATHS "{sdk.as_posix()}" REQUIRED)\n'
                              "add_executable(app main.cpp)\n"
                              "target_link_libraries(app PRIVATE ${TERNKIT_LIBRARY})\n",
            "main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        self.assertIn('libs = ["TernKit-1.2"]', (project / "mud.pure.toml").read_text(encoding="utf-8"))

    def test_libraries_in_the_tree_and_declared_ones(self):
        project = self.make_project("tree", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(tree CXX)\n"
                              "include(FetchContent)\n"
                              f"FetchContent_Declare(basic-leaf GIT_REPOSITORY {self.leaf} GIT_TAG v1)\n"
                              "FetchContent_MakeAvailable(basic-leaf)\n"
                              "add_subdirectory(third_party/alpha)\nadd_subdirectory(third_party/unused)\n"
                              "add_executable(tree main.cpp)\n"
                              "target_link_libraries(tree PRIVATE alpha basic-leaf::basic-leaf)\n",
            "main.cpp": '#include "basic_leaf.hpp"\nint alpha();\nint main() { return alpha() + basic_leaf_value() - 43; }\n',
            "third_party/alpha/CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(alpha CXX)\n"
                                                "add_library(alpha STATIC alpha.cpp)\n"
                                                "install(TARGETS alpha EXPORT alpha-targets ARCHIVE DESTINATION lib)\n"
                                                "install(EXPORT alpha-targets FILE alpha-config.cmake DESTINATION lib/cmake/alpha)\n",
            "third_party/alpha/alpha.cpp": "int alpha() { return 1; }\n",
            "third_party/unused/CMakeLists.txt": "project(unused CXX)\nadd_library(unused STATIC u.cpp)\n",
            "third_party/unused/u.cpp": "int unused() { return 1; }\n"})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        self.assertIn('[dependencies]\nalpha = { path = "third_party/alpha" }\n'
                      f'basic-leaf = {{ git = "{self.leaf}", tag = "v1" }}\n', manifest)
        self.assertNotIn("unused", manifest)
        self.same(project)
        self.assertOk(self.mud("run", "--pure", cwd=project))

    def test_an_archive_that_only_the_tests_use(self):
        url, sha256 = self.lib_archive("basic-leaf")
        project = self.make_project("archive", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(archive CXX)\nenable_testing()\n"
                              "find_package(basic-leaf)\nif(NOT basic-leaf_FOUND)\n  include(FetchContent)\n"
                              f"  FetchContent_Declare(basic-leaf URL {url} URL_HASH SHA256={sha256})\n"
                              "  FetchContent_MakeAvailable(basic-leaf)\nendif()\n"
                              "add_executable(archive main.cpp)\nadd_executable(check check.cpp)\n"
                              "target_link_libraries(check PRIVATE basic-leaf::basic-leaf)\nadd_test(NAME check COMMAND check)\n",
            "main.cpp": "int main() {}\n",
            "check.cpp": '#include "basic_leaf.hpp"\nint main() { return basic_leaf_value() - 42; }\n'})
        self.assertOk(self.mud("init", "--pure", cwd=project))
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        self.assertIn(f'[dev-dependencies]\nbasic-leaf = {{ url = "{url}", sha256 = "{sha256}" }}\n', manifest)
        self.same(project)
        self.assertOk(self.mud("test", "--pure", cwd=project))

    def test_a_project_that_mud_toml_says_all_of(self):
        """Nothing is left for a build.cmake, and both builds have the same libraries."""
        project = self.make_project("whole", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(whole VERSION 1.4.0 LANGUAGES CXX)\n"
                              "set(CMAKE_CXX_STANDARD 17)\nfind_package(basic-leaf REQUIRED)\n"
                              "configure_file(src/version.h.in version.h)\n"
                              "add_library(core src/a.cpp src/b.cpp src/c.cpp src/d.cpp)\n"
                              "target_include_directories(core PUBLIC include PRIVATE ${CMAKE_CURRENT_BINARY_DIR})\n"
                              "target_link_libraries(core PUBLIC basic-leaf::basic-leaf)\n"
                              "add_executable(whole app/main.cpp)\ntarget_link_libraries(whole PRIVATE core)\n"
                              "enable_testing()\nforeach(name one two)\n  add_executable(${name} tests/${name}.cpp)\n"
                              "  target_include_directories(${name} PRIVATE tests/support)\n"
                              "  target_link_libraries(${name} PRIVATE core)\n  add_test(NAME ${name} COMMAND ${name})\nendforeach()\n"
                              "add_executable(reads tests/reads.cpp)\n"
                              "add_test(NAME reads COMMAND reads ${CMAKE_CURRENT_SOURCE_DIR}/data/a.txt WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/data)\n"
                              "find_package(Python3 REQUIRED COMPONENTS Interpreter)\n"
                              "add_test(NAME spec COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/spec.py \"$<TARGET_FILE:whole>\")\n",
            "src/version.h.in": '#define WHOLE_VERSION "@PROJECT_VERSION@"\n',
            "src/a.cpp": '#include "whole.h"\n#include "version.h"\nconst char* version() { return WHOLE_VERSION; }\n',
            **{f"src/{name}.cpp": f"int {name}() {{ return 0; }}\n" for name in "bcd"},
            "src/old.cpp": "#error nothing compiles this\n",
            "include/whole.h": "#pragma once\nconst char* version();\n",
            "app/main.cpp": '#include <cstdio>\n#include "basic_leaf.hpp"\n#include "whole.h"\n'
                            'int main() { std::printf("%s %d\\n", version(), basic_leaf_value()); }\n',
            "tests/support/check.h": "#pragma once\n",
            "tests/one.cpp": '#include <check.h>\nint main() {}\n', "tests/two.cpp": '#include <check.h>\nint main() {}\n',
            "tests/reads.cpp": '#include <cstdio>\nint main(int count, char** words) {\n'
                               '  return count == 2 && std::fopen(words[1], "r") && std::fopen("a.txt", "r") ? 0 : 1;\n}\n',
            "data/a.txt": "x\n",
            "spec.py": "import subprocess, sys\nout = subprocess.run([sys.argv[1]], capture_output=True, text=True).stdout\n"
                       "sys.exit(0 if out == '1.4.0 42\\n' else 1)\n"})
        self.assertOk(self.mud("add", "basic-leaf", cwd=project))
        self.assertOk(self.mud("init", "--pure", cwd=project))
        self.assertFalse((project / "build.pure.cmake").exists())
        manifest = (project / "mud.pure.toml").read_text(encoding="utf-8")
        for part in ('sources = ["src/*.cpp", "!src/old.cpp"]\n',
                     '[[test]]\nmain = "tests/*.cpp"\ninclude = ["tests/support"]\n',
                     '[[test]]\nname = "reads"\nmain = "tests/reads.cpp"\nargs = ["a.txt"]\nfolder = "data"\n',
                     '"spec.py", "{bin.whole}"]\n'):
            self.assertIn(part, manifest)
        compared = self.mud("compare", cwd=project)
        self.assertOk(compared)
        self.assertEqual(compared.out, f"No difference in the dev build on {SYSTEM}: 1 program, 8 source files, 4 tests\n")
        self.assertNotIn("Building", compared.err)
        self.assertEqual(len(self.entries("basic-leaf")), 1)
        env = self.env()
        env["PATH"] = os.path.dirname(sys.executable) + os.pathsep + env["PATH"]
        tested = self.mud("test", "--pure", cwd=project, env=env)
        self.assertOk(tested)
        self.assertIn("4 tests", tested.err)
        self.same(project)

    # --- What is refused ----------------------------------------------------------------------

    def fails(self, project, text, *args):
        failed = self.mud(*args, cwd=project)
        self.assertExit(failed, 2)
        self.assertErrorFormat(failed)
        self.assertIn(text, failed.err, msg=repr(failed))

    def test_errors(self):
        cmake = {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(a CXX)\nadd_executable(a a.cpp)\n",
                 "a.cpp": "int main() {}\n"}
        project = self.make_project("a", cmake)
        for command in (("compare",), ("build", "--pure"), ("test", "--pure")):
            self.fails(project, "there is no mud.pure.toml in", *command)
        self.fails(project, "`--pure` takes no other option of `mud init`", "init", "--pure", "--lib")
        (project / "mud.pure.toml").write_text('[package]\nname = "a"\nversion = "1.0.0"\n[cmake]\nroot = "CMakeLists.txt"\n')
        self.fails(project, "mud.pure.toml has `cmake.root`", "build", "--pure")
        self.fails(project, "there is a mud.pure.toml already", "init", "--pure")
        (project / "mud.pure.toml").write_text('[package]\nname = "a"\nversion = "1.0.0"\n[[bin]]\nname = 1\n')
        self.fails(project, "mud.pure.toml:4: ", "compare")
        self.fails(self.make_project("empty", {"a.txt": ""}), "there is no CMakeLists.txt in", "init", "--pure")
        native = self.make_project("native", {"mud.toml": '[package]\nname = "n"\nversion = "1.0.0"\n', "src/main.cpp": "int main() {}\n"})
        self.fails(native, "there is no CMakeLists.txt in", "compare")
        whole = self.make_project("whole", {**cmake, "mud.toml": '[workspace]\nmembers = ["m"]\n',
                                            "m/mud.toml": '[package]\nname = "m"\nversion = "1.0.0"\n', "m/src/main.cpp": "int main() {}\n"})
        self.fails(whole, "does not work in a workspace", "init", "--pure")
        self.fails(whole, "does not work in a workspace", "compare")


if __name__ == "__main__":
    unittest.main()
