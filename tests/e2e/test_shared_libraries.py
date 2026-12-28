"""Libraries built as shared ones because the user asks for it: the built program starts from
`mud run`, from `mud test` and by hand. docs/contracts/interception.md, "Shared libraries"."""

import os
import re
import shutil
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

    def insists(self, name, package=None, target=None):
        """A project that insists on `name` as a shared file, takes the name to load from it, and links
        nothing."""
        package, target = package or name, target or f"{name}::{name}"
        return self.make_project("insists-" + name, {
            "CMakeLists.txt": f"""\
cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
find_package({package} REQUIRED)
get_target_property(file {target} LOCATION)
if(NOT file MATCHES "[.](so|dylib|dll)([.0-9]*)$")
  message(FATAL_ERROR "\\"${{file}}\\" is not a ${{CMAKE_SHARED_LIBRARY_SUFFIX}} shared library")
endif()
get_target_property(configs {target} IMPORTED_CONFIGURATIONS)
if(configs AND NOT WIN32)
  list(GET configs 0 config)
  get_target_property(file {target} IMPORTED_SONAME_${{config}})
endif()
get_filename_component(name "${{file}}" NAME)
add_executable(app main.cpp)
target_compile_definitions(app PRIVATE "LIBRARY_FILE=\\"${{name}}\\"")
target_link_libraries(app PRIVATE ${{CMAKE_DL_LIBS}})
""",
            "main.cpp": f"""\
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
int main() {{
  auto library = LOAD(LIBRARY_FILE);
  if (!library) {{ std::puts("not found"); return 1; }}
  auto answer = reinterpret_cast<int (*)()>(FIND(library, "{name}_answer"));
  std::printf("%d\\n", answer());
}}
"""})

    def ask(self, project, name):
        """Does what the help of a build that needs a shared library says."""
        text = (project / "mud.toml").read_text(encoding="utf-8")
        changed = re.sub(rf'{name} = "([^"]*)"', rf'{name} = {{ version = "\1", {ASKED} }}', text)
        self.assertNotEqual(changed, text)
        (project / "mud.toml").write_text(changed, encoding="utf-8")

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
        project = self.insists("otter")
        self.assertOk(self.mud("add", "otter", cwd=project))
        self.fails(project, "is not a", "this project needs `otter` as a shared library: set "
                   "`options = { BUILD_SHARED_LIBS = true }` on it in mud.toml, or `mud remove otter` undoes the add")
        self.ask(project, "otter")
        self.runs(project, "42\n")

    def test_a_project_that_needs_what_cannot_be_shared(self):
        """The help names the option only where it is not refused."""
        url, rev = self.lib_repo("mv-tern")
        cmake = ["cmake", "-G", "Ninja", "-DCMAKE_INSTALL_PREFIX={prefix}", "-DCMAKE_BUILD_TYPE=Release", "{source}"]
        self.index["tern"] = {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev, "build": "commands",
                              "commands": {"tools": ["cmake", "ninja"], "configure": [cmake],
                                           "build": [["cmake", "--build", "."]],
                                           "install": [["cmake", "--install", "."]]}}
        self.registry(self.index)
        project = self.insists("tern")
        self.assertOk(self.mud("add", "tern", cwd=project))
        failed = self.fails(project, "this project needs `tern` as a shared library, and mud can build it only "
                            "as a static one: `mud remove tern` undoes the add")
        self.assertNotIn("BUILD_SHARED_LIBS", failed.err)

    def test_a_sources_recipe(self):
        """The define of the shared build is the user's to give; on Windows a `.def` file among the
        sources, as libusb has one, says what the library exports, or CMake exports all of it."""
        url, rev = self.lib_repo("mv-tern")
        rev = self.lib_commit("mv-tern", {"tern.def": '; what it exports\nLIBRARY "tern-1.0.dll"\nEXPORTS\n  tern_origin\n'})
        program = {"src/main.cpp": '#include <cstdio>\n#include <tern.h>\n'
                                   'int main() { std::printf("%d\\n", tern_origin()); }\n'}
        everything = "options = { BUILD_SHARED_LIBS = true, CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true }"
        for name, files, options in (("exports", ["tern.c", "tern.def"], ASKED), ("all", ["tern.c"], everything)):
            with self.subTest(name):
                self.index["tern"] = {"version": "1.0.0", "git": url, "rev": rev, "build": "sources",
                                      "sources": {"files": files, "headers": ["tern.h"]}}
                self.registry(self.index)
                self.runs(self.make_project(name, {
                    "mud.toml": manifest(f'tern = {{ version = "*", {options} }}'), **program}), "66\n")
                if WINDOWS and name == "exports":  # the name that the import library asks for
                    (entry,) = self.entries("tern")
                    self.assertTrue((entry.path / "bin" / "tern-1.0.dll").is_file(), msg=str(entry.path))
                self.runs(self.make_project(name + "-static", {"mud.toml": manifest('tern = "*"'), **program}), "66\n")
        if WINDOWS:
            self.fails(self.make_project("none", {
                "mud.toml": manifest(f'tern = {{ version = "*", {ASKED} }}'), **program}),
                "which exports nothing that a program could link", "CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS")

    def recipes(self, **recipes):
        """Puts sh-newt and sh-eel into the index, built as `recipes` says."""
        for name, recipe in recipes.items():
            if name not in self.index:
                url, rev = self.lib_repo(f"sh-{name}")
                self.index[name] = {"version": "1.0.5", "git": url, "tag": "v1", "rev": rev}
            self.index[name].update(recipe)
        self.registry(self.index)

    def program(self, *names):
        return {"src/main.cpp": "#include <cstdio>\n" + "".join(f"#include <{name}.h>\n" for name in names)
                + "int main() { std::printf(\"" + " ".join("%d" for _ in names) + '\\n", '
                + ", ".join(f"{name}_answer()" for name in names) + "); }\n"}

    def built_with(self, name, build, args):
        """A library that a recipe for its own build system builds: shared when asked, static when not,
        side by side; loading another shared one; and for a project that insists on a shared file."""
        plain = {"newt": "200", "eel": "300"}[name]
        with_otter = {"newt": "242", "eel": "342"}[name]
        self.recipes(**{name: {"build": build}})
        asked = f'{name} = {{ version = "*", {ASKED} }}'
        project = self.make_project("app", {"mud.toml": manifest(asked), **self.program(name)})
        self.runs(project, plain + "\n")
        (shared,) = self.entries(name)
        self.assertEqual(list(shared.path.glob("lib/*.a")), [])
        (project / "mud.toml").write_text(manifest(f'{name} = "*"'), encoding="utf-8")
        self.runs(project, plain + "\n")
        (static,) = [entry for entry in self.entries(name) if entry.path != shared.path]
        self.assertNotEqual(list(static.path.glob("lib/*.a")), [])
        (project / "mud.toml").write_text(manifest(asked), encoding="utf-8")
        self.assertNotIn(f"Building {name}", self.runs(project, plain + "\n").err)

        project = self.insists(name, *(("newt", "newt::newt-1.0") if name == "newt" else ()))
        self.assertOk(self.mud("add", name, cwd=project))
        self.fails(project, f"this project needs `{name}` as a shared library: set "
                   "`options = { BUILD_SHARED_LIBS = true }` on it in mud.toml")
        self.ask(project, name)
        self.runs(project, plain + "\n")

        # It loads another one, which the program is told nothing of.
        self.recipes(**{name: {"build": build, "commands": {"deps": ["otter"], "args": args}}})
        both = f'{asked}\notter = {{ version = "*", {ASKED} }}'
        self.runs(self.make_project("both", {"mud.toml": manifest(both), **self.program(name)}), with_otter + "\n")

    @unittest.skipIf(WINDOWS, "a configure script needs a Unix shell")
    def test_an_autotools_recipe(self):
        self.built_with("newt", "autotools", ["--with-otter"])

    @unittest.skipIf(WINDOWS or not shutil.which("meson"), "needs Meson, and Linux or macOS")
    def test_a_meson_recipe(self):
        self.built_with("eel", "meson", ["-Dotter=enabled"])

    def test_what_cannot_be_shared_is_refused(self):
        url, _ = self.lib_repo("mv-tern")
        main = {"src/main.cpp": "int main() {}\n"}
        self.fails(self.make_project("static-only", {**main, "mud.toml": manifest(
            f'tern = {{ git = "{url}", tag = "v1", {ASKED} }}')}),
            "`tern` is asked for as a shared library (`BUILD_SHARED_LIBS`), and its build installs none")
        self.fails(self.make_project("own-commands", {**main, "mud.toml": manifest(
            f'tern = {{ git = "{url}", tag = "v1", build = "commands", {ASKED}, '
            'commands = { tools = ["cmake"], build = [["cmake", "--version"]], install = [["cmake", "--version"]] } }')}),
            "and it is built by the commands of a recipe, which make a static one")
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
