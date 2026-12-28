"""Libraries built as shared ones because the user asks for it: the built program starts from
`mud run`, from `mud test` and by hand. docs/contracts/interception.md, "Shared libraries"."""

import os
import re
import subprocess
import sys
import unittest

from mudtest import MudTestCase

ASKED = "options = { BUILD_SHARED_LIBS = true }"
# Reads a variable of the library too, which on Windows needs the define of the shared build.
OTTER_MAIN = (
    "#include <otter.h>\n#include <cstdio>\n"
    'int main() { int answer = otter_answer(); std::printf("%s %d %d\\n", OTTER_KIND, answer, otter_calls); }\n'
)
SHARED, STATIC = "shared 42 1\n", "static 42 1\n"
WINDOWS = sys.platform == "win32"


def manifest(dependencies, rest=""):
    return f'[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n{dependencies}\n{rest}'


class SharedLibraries(MudTestCase):
    def setUp(self):
        super().setUp()
        self.index = {}
        for name in ("otter", "raft", "pike"):
            url, rev = self.lib_repo(f"sh-{name}")
            self.index[name] = {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}
        self.registry(self.index)

    def by_hand(self, project, name="app"):
        """The program as a user starts it: from another folder, with no help from mud."""
        file = name + (".exe" if WINDOWS else "")
        (program,) = [p for p in (project / ".mud" / "build" / "dev").rglob(file) if p.is_file()]
        env = {k: v for k, v in os.environ.items()
               if not re.match(r"(LD|DYLD)_|MUD_", k)}
        ran = subprocess.run([str(program)], cwd=self.tmp, env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, msg=f"{program}: {ran}")
        return ran.stdout

    def runs(self, project, out):
        """The program starts in each way there is."""
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, out, msg=repr(ran))
        self.assertEqual(self.by_hand(project), out)
        self.assertRunsAgain(project, out)
        return ran

    def fails(self, project, *texts):
        failed = self.mud("build", cwd=project)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)
        for text in texts:
            self.assertIn(text, failed.err, msg=repr(failed))
        return failed

    def test_a_mud_project(self):
        project = self.make_project("app", {
            "mud.toml": manifest(f'otter = {{ version = "*", {ASKED} }}'),
            "src/main.cpp": OTTER_MAIN,
            "tests/otter.cpp": "#include <otter.h>\nint main() { return otter_answer() == 42 ? 0 : 1; }\n"})
        self.runs(project, SHARED)
        self.assertOk(self.mud("test", cwd=project))
        self.assertEqual(self.by_hand(project, "test_otter"), "")
        # The static build is another entry, and both stay.
        (project / "mud.toml").write_text(manifest('otter = "*"'), encoding="utf-8")
        self.runs(project, STATIC)
        self.assertEqual(len(self.entries("otter")), 2)
        (project / "mud.toml").write_text(manifest(f'otter = {{ version = "*", {ASKED} }}'), encoding="utf-8")
        self.assertNotIn("Building otter", self.runs(project, SHARED).err)

    def test_a_cmake_project(self):
        files = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C CXX)\n"
                              "enable_testing()\nadd_subdirectory(tools)\n",
            # A project that says what run path its programs have.
            "tools/CMakeLists.txt": "find_package(otter REQUIRED)\nset(CMAKE_BUILD_RPATH /nowhere)\n"
                                    "set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)\n"
                                    "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE otter::otter)\n"
                                    # A program that the build itself runs.
                                    "add_custom_command(TARGET app POST_BUILD COMMAND app)\n"
                                    "add_test(NAME app COMMAND app)\n",
            "tools/main.cpp": OTTER_MAIN}
        for kind, cmake in (("open", '[cmake]\nroot = "CMakeLists.txt"\nfrom-machine = ["*"]\n'),
                            ("isolated", '[cmake]\nroot = "CMakeLists.txt"\n')):
            with self.subTest(kind):
                project = self.make_project(kind, {
                    **files, "mud.toml": manifest(f'otter = {{ version = "*", {ASKED} }}', cmake)})
                self.runs(project, SHARED)
                self.assertOk(self.mud("test", cwd=project))

    def test_a_library_without_a_package(self):
        # mud writes the package; and a project links it by its name alone.
        main = '#include <pike.h>\n#include <cstdio>\nint main() { std::printf("%d\\n", pike_answer()); }\n'
        pike = f'pike = {{ version = "*", {ASKED} }}'
        self.runs(self.make_project("app", {"mud.toml": manifest(pike), "src/main.cpp": main}), "30\n")
        cmake = "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C CXX)\nadd_executable(app main.cpp)\n"
        for name, link in (
            ("by-name", "target_link_libraries(app PRIVATE pike)\n"),
            ("by-file", "find_library(PIKE pike REQUIRED)\ntarget_link_libraries(app PRIVATE ${PIKE})\n"),
        ):
            if WINDOWS and name == "by-name":
                continue  # there a linker is told no folders
            with self.subTest(name):
                self.runs(self.make_project(name, {
                    "mud.toml": manifest(pike, '[cmake]\nroot = "CMakeLists.txt"\nfrom-machine = ["*"]\n'),
                    "CMakeLists.txt": cmake + link, "main.cpp": main}), "30\n")

    def test_one_shared_library_loads_another(self):
        # raft marks nothing for export, which on Windows an option of CMake's makes up for.
        main = '#include <raft.h>\n#include <cstdio>\nint main() { std::printf("%d\\n", raft_answer()); }\n'
        everything = "options = { BUILD_SHARED_LIBS = true, CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true }"
        for otter in (f'otter = {{ version = "*", {ASKED} }}', 'otter = "*"'):
            with self.subTest(otter):
                self.runs(self.make_project("app" + str(len(otter)), {
                    "mud.toml": manifest(f'raft = {{ version = "*", {everything} }}\n{otter}'),
                    "src/main.cpp": main}), "142\n")

    @unittest.skipUnless(WINDOWS, "elsewhere a library exports everything")
    def test_a_dll_that_exports_nothing(self):
        self.fails(self.make_project("app", {
            "mud.toml": manifest(f'raft = {{ version = "*", {ASKED} }}'),
            "src/main.cpp": "int main() {}\n"}),
            "which exports nothing that a program could link", "CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS")

    def test_a_project_that_loads_the_library_while_it_runs(self):
        """As SDL3 does with libusb: it insists on a shared file, takes the name to load from it, and
        links nothing."""
        project = self.make_project("app", {
            "CMakeLists.txt": """\
cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
find_package(otter REQUIRED)
get_target_property(configs otter::otter IMPORTED_CONFIGURATIONS)
list(GET configs 0 config)
get_target_property(file otter::otter IMPORTED_LOCATION_${config})
if(NOT file MATCHES "[.](so|dylib|dll)([.0-9]*)$")
  message(FATAL_ERROR "\\"${file}\\" is not a ${CMAKE_SHARED_LIBRARY_SUFFIX} shared library")
endif()
if(NOT WIN32)
  get_target_property(file otter::otter IMPORTED_SONAME_${config})
endif()
get_filename_component(name "${file}" NAME)
add_executable(app main.cpp)
target_compile_definitions(app PRIVATE "OTTER_FILE=\\"${name}\\"")
target_link_libraries(app PRIVATE ${CMAKE_DL_LIBS})
""",
            "main.cpp": """\
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#define LOAD(file) LoadLibraryA(file)
#define FIND(library, name) GetProcAddress(library, name)
#else
#include <dlfcn.h>
#define LOAD(file) dlopen(file, RTLD_NOW)
#define FIND(library, name) dlsym(library, name)
#endif
int main() {
  auto library = LOAD(OTTER_FILE);
  if (!library) { std::puts("not found"); return 1; }
  auto answer = reinterpret_cast<int (*)()>(FIND(library, "otter_answer"));
  std::printf("%d\\n", answer());
}
"""})
        self.assertOk(self.mud("add", "otter", cwd=project))
        self.fails(project, "is not a", "this project needs `otter` as a shared library: set "
                   "`options = { BUILD_SHARED_LIBS = true }` on it in mud.toml, or `mud remove otter` undoes the add")
        text = (project / "mud.toml").read_text(encoding="utf-8")
        changed = re.sub(r'otter = "([^"]*)"', rf'otter = {{ version = "\1", {ASKED} }}', text)
        self.assertNotEqual(changed, text)
        (project / "mud.toml").write_text(changed, encoding="utf-8")
        self.runs(project, "42\n")

    def test_what_cannot_be_shared_is_refused(self):
        url, _ = self.lib_repo("mv-tern")
        main = {"src/main.cpp": "int main() {}\n"}
        self.fails(self.make_project("static-only", {**main, "mud.toml": manifest(
            f'tern = {{ git = "{url}", tag = "v1", {ASKED} }}')}),
            "`tern` is asked for as a shared library (`BUILD_SHARED_LIBS`), and its build installs none")
        self.fails(self.make_project("recipe", {**main, "mud.toml": manifest(
            f'tern = {{ git = "{url}", tag = "v1", build = "sources", {ASKED}, '
            'sources = { files = ["tern.c"], headers = ["tern.h"] } }')}),
            "and it is built by a recipe, which makes a static one")
        self.make_project("greet", {
            "mud.toml": '[package]\nname = "greet"\nversion = "0.1.0"\n',
            "include/greet.h": "int greet();\n", "src/greet.cpp": "int greet() { return 1; }\n"})
        self.fails(self.make_project("mud-library", {**main, "mud.toml": manifest(
            f'greet = {{ path = "../greet", {ASKED} }}')}),
            "and it is a mud project, which mud builds as a static one")
        if WINDOWS:
            text = manifest(f'otter = {{ version = "*", {ASKED} }}')
            self.fails(self.make_project("static-runtime", {**main, "mud.toml": text.replace(
                "[dependencies]", '[build]\nmsvc-runtime = "static"\n\n[dependencies]')}),
                "and this project links the static MSVC runtime")


if __name__ == "__main__":
    unittest.main()
