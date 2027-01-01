"""`mud install`: what lands in the prefix works there, without mud, the build folder or the store.
docs/contracts/install.md."""

import os
import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

from mudtest import AS_ROOT, MudTestCase

WINDOWS = sys.platform == "win32"
EXE = ".exe" if WINDOWS else ""
STATIC = "lib/{}.lib" if WINDOWS else "lib/lib{}.a"
ASKED = "options = { BUILD_SHARED_LIBS = true, CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true }"

HELLO = {
    "mud.toml": '[package]\nname = "hello"\nversion = "0.1.0"\n',
    "src/main.cpp": '#include <cstdio>\nint main() { std::puts("hello"); }\n',
    "LICENSE": "do as you like\n",
}
GREET = {
    "mud.toml": '[package]\nname = "greet"\nversion = "1.2.0"\n\n[lib]\ndefines = ["GREET_WORD=\\"good day\\""]\n',
    "include/greet/greet.hpp": "#pragma once\nint greet_answer();\n"
                               "inline const char* greet_word() { return GREET_WORD; }\n",
    "include/greet/detail/.hidden.hpp": "",
    "src/greet.cpp": "#include <greet/greet.hpp>\nint greet_answer() { return 42; }\n",
    "tests/greet.cpp": "#include <greet/greet.hpp>\nint main() { return greet_answer() == 42 ? 0 : 1; }\n",
    "COPYING": "do as you like\n",
}
CONSUMER = '#include <greet/greet.hpp>\n#include <cstdio>\n' \
           'int main() { std::printf("%s %d\\n", greet_word(), greet_answer()); }\n'


class InstallCase(MudTestCase):
    def setUp(self):
        super().setUp()
        self.out = self.tmp / "out"

    def install(self, project, *args, env=None):
        ran = self.mud("install", "--prefix", self.out, *args, cwd=project, env=env)
        self.assertOk(ran)
        return ran

    def installed(self):
        return {p.relative_to(self.out).as_posix() for p in self.out.rglob("*") if not p.is_dir()}

    def assertMovable(self, *names):
        """No installed file names the build folder, the store or the prefix, all in the folder of
        the test, nor `names`. But for the objects that Visual C++ makes, each with its own path."""
        found = []
        for path in self.out.rglob("*"):
            if path.is_file() and path.suffix != ".lib":
                content = path.read_bytes().replace(b"\\", b"/")
                for folder in (self.tmp, *names):
                    at = content.find(Path(folder).as_posix().encode())
                    if at >= 0:
                        found.append((path.name, content[max(0, at - 40):at + 160]))
        self.assertEqual(found, [])

    def away(self, *folders):
        """Takes folders out of reach, and the installed tree to another place."""
        self.assertMovable()
        for folder in folders:
            folder.rename(folder.with_name(folder.name + "-away"))
        moved = self.tmp / "moved here"
        self.out.rename(moved)
        self.out = moved

    def start(self, program, env=None):
        clean = {k: v for k, v in os.environ.items() if not re.match(r"(LD|DYLD)_|MUD_", k)}
        ran = subprocess.run([str(program)], cwd=self.tmp, env={**clean, **(env or {})},
                             capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, 0, msg=f"{program}: {ran}")
        return ran.stdout

    def cmake(self, name, files, *args, build_type="Release", works=True):
        """Builds a CMake project with the real CMake and no mud. Gives its build folder."""
        project = self.make_project(name, files)
        build = project / f"build-{build_type}"
        env = self.compiler_env()
        cmake = self.env().get("MUD_CMAKE", "cmake")
        configure = [cmake, "-S", str(project), "-B", str(build), "-G", "Ninja",
                     f"-DCMAKE_BUILD_TYPE={build_type}", *map(str, args)]
        if self.env().get("MUD_NINJA"):
            configure.append("-DCMAKE_MAKE_PROGRAM=" + Path(self.env()["MUD_NINJA"]).as_posix())
        for command in (configure, [cmake, "--build", str(build)]):
            ran = subprocess.run(command, env=env, capture_output=True, text=True, errors="replace", timeout=600)
            if ran.returncode != 0:
                self.assertFalse(works, msg=f"{command}\n{ran.stdout}\n{ran.stderr}")
                return ran.stdout + ran.stderr
        self.assertTrue(works, msg="it was built")
        return build

    def plain_library(self, name, prefix, shared=False):
        """A fixture library as the user of an installed one has it: built by CMake alone."""
        source = self.tmp / "plain" / name
        self._copy_lib(name, source)
        self.cmake(source, {}, f"-DCMAKE_INSTALL_PREFIX={prefix.as_posix()}",
                   f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}", f"-DOTTER_BUILD_SHARED={'ON' if shared else 'OFF'}")
        cmake = self.env().get("MUD_CMAKE", "cmake")
        subprocess.run([cmake, "--install", str(source / "build-Release")], check=True, capture_output=True)

    def compiler_env(self):
        """The user's environment; on Windows that of a Visual Studio prompt."""
        env = {k: v for k, v in os.environ.items() if not k.startswith("MUD_")}
        if WINDOWS and not shutil.which("cl"):
            where = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
            found = subprocess.run([str(where), "-latest", "-products", "*", "-property", "installationPath"],
                                   capture_output=True, text=True, check=True).stdout.strip()
            script = Path(found) / "VC/Auxiliary/Build/vcvars64.bat"
            said = subprocess.run(f'"{script}" >nul && set', shell=True, env=env, capture_output=True,
                                  text=True, errors="replace", check=True).stdout
            env = dict(line.split("=", 1) for line in said.splitlines() if "=" in line)
        return env

    def consumer(self, find="find_package(greet 1.1 REQUIRED)\n", main=CONSUMER):
        return {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C CXX)\n"
                                  + find + "add_executable(app main.cpp)\n"
                                           "target_link_libraries(app PRIVATE greet::greet)\n",
                "main.cpp": main}


class Programs(InstallCase):
    def test_a_program(self):
        project = self.make_project("hello", HELLO)
        ran = self.install(project)
        self.assertEqual(self.installed(), {"bin/hello" + EXE, "share/licenses/hello/LICENSE"})
        self.assertIn(f"  Installing `hello` in {self.out}\n", ran.err)
        self.assertIn(f"  Installing bin/hello{EXE}\n", ran.err)
        self.assertIn("  Installing share/licenses/ (1 file)\n", ran.err)
        self.assertIn("Finished release", ran.err)
        listed = (project / ".mud/build/release/install_manifest.txt").read_text().splitlines()
        self.assertEqual({Path(line) for line in listed}, {self.out / name for name in self.installed()})
        self.away(project, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("hello" + EXE)), "hello\n")

    def test_what_is_refused(self):
        project = self.make_project("hello", HELLO)
        failed = self.mud("install", cwd=project)
        self.assertExit(failed, 2)
        self.assertIn("`mud install` needs `--prefix <folder>`", failed.err)
        self.assertFalse((project / ".mud").exists())
        failed = self.mud("install", "--prefix", self.out, "--release", cwd=project)
        self.assertExit(failed, 2)
        self.assertIn("it installs the release build unless you say `--profile dev`", failed.err)
        tests = self.make_project("tests", {"mud.toml": '[package]\nname = "none"\nversion = "0.1.0"\n',
                                            "tests/a.cpp": "int main() {}\n"})
        failed = self.mud("install", "--prefix", self.out, cwd=tests)
        self.assertExit(failed, 1)
        self.assertIn("`none` has nothing to install", failed.err)
        self.assertFalse(self.out.exists())

    @unittest.skipIf(WINDOWS or AS_ROOT, "root may write anywhere")
    def test_a_prefix_that_cannot_be_written(self):
        project = self.make_project("hello", HELLO)
        self.out.mkdir(mode=0o555)
        failed = self.mud("install", "--prefix", self.out, cwd=project)
        self.assertExit(failed, 1)
        self.assertIn("DESTDIR", self.assertErrorFormat(failed, require_help=True)[1])
        # One whose folder cannot be made, of which CMake says so in other words.
        failed = self.mud("install", "--prefix", self.out / "app", cwd=project)
        self.assertExit(failed, 1)
        self.assertIn("DESTDIR", self.assertErrorFormat(failed, require_help=True)[1])

    def test_code_that_only_the_programs_share_stays_inside_them(self):
        """Without public headers nobody else can use it."""
        files = {**HELLO, "src/word.hpp": "#pragma once\nconst char* word();\n",
                 "src/word.cpp": '#include "word.hpp"\nconst char* word() { return "hello"; }\n',
                 "src/main.cpp": '#include "word.hpp"\n#include <cstdio>\nint main() { std::puts(word()); }\n'}
        project = self.make_project("hello", files)
        for profile in ("release", "dev"):
            self.install(project, "--profile", profile)
            self.assertEqual(self.installed(), {"bin/hello" + EXE, "share/licenses/hello/LICENSE"})
        # With a public header it is a library too.
        (project / "include").mkdir()
        (project / "src/word.hpp").rename(project / "include/word.hpp")
        self.install(project)
        self.assertLessEqual({STATIC.format("hello"), "include/word.hpp", "lib/cmake/hello/helloConfig.cmake"},
                             self.installed())

    @unittest.skipUnless(WINDOWS, "a prefix has a drive there")
    def test_destdir_with_a_drive(self):
        project = self.make_project("greet", GREET)
        ran = self.mud("install", "--prefix", "C:/opt/greet", cwd=project,
                       env={**self.env(), "DESTDIR": str(self.tmp / "stage")})
        self.assertOk(ran)
        self.assertIn("in $DESTDIR\\opt\\greet\n", ran.err)
        self.assertIn("Installing lib/greet.lib\n", ran.err)
        self.assertTrue((self.tmp / "stage/opt/greet/lib/greet.lib").is_file())

    @unittest.skipIf(WINDOWS, "DESTDIR is for packages of Linux and macOS")
    def test_destdir(self):
        project = self.make_project("greet", GREET)
        stage = self.tmp / "stage"
        ran = self.mud("install", "--prefix", "/opt/greet", cwd=project,
                       env={**self.env(), "DESTDIR": str(stage)})
        self.assertOk(ran)
        self.assertIn("in $DESTDIR/opt/greet\n", ran.err)
        self.out = stage / "opt/greet"
        self.assertIn("lib/libgreet.a", self.installed())
        self.assertMovable("/opt/greet")

    def test_build_and_install_do_not_compile_twice(self):
        project = self.make_project("greet", GREET)
        self.assertOk(self.mud("build", "--release", cwd=project))
        objects = {p: p.stat().st_mtime_ns for p in (project / ".mud").rglob("*.o*") if p.is_file()}
        self.install(project)
        self.assertOk(self.mud("build", "--release", cwd=project))
        for path, time in objects.items():
            self.assertEqual(path.stat().st_mtime_ns, time, msg=str(path))
        # A header that was added is installed too.
        (project / "include/greet/more.hpp").write_text("#pragma once\n")
        self.install(project)
        self.assertIn("include/greet/more.hpp", self.installed())


class Again(InstallCase):
    """What an install puts over the last one."""

    def test_what_the_project_no_longer_has_goes(self):
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "1.0.0"\n\n[[bin]]\nname = "app"\nmain = "src/main.cpp"\n'
                        'gui = true\nfiles = ["levels"]\n',
            "src/main.cpp": "int main() {}\n", "src/part.cpp": "int part() { return 1; }\n",
            "include/app/part.h": "int part();\n", "include/app/old/gone.h": "int gone();\n",
            "levels/one.txt": "1", "levels/Two.txt": "2", "levels/three.txt": "3", "levels/four.txt": "4"})
        self.install(project)
        beside = self.out / ("app.app/Contents/Resources/levels" if sys.platform == "darwin" else "bin/levels")
        (self.out / "notes.txt").write_text("mine")
        (beside / "four.txt").write_text("changed by somebody")
        for gone in ("levels/one.txt", "levels/four.txt", "include/app/old/gone.h"):
            (project / gone).unlink()
        (project / "levels/Two.txt").rename(project / "levels/two.txt")
        self.install(project)
        self.assertEqual(sorted(path.name for path in beside.iterdir()), ["four.txt", "three.txt", "two.txt"])
        self.assertFalse((self.out / "include/app/old").exists())
        self.assertTrue((self.out / "include/app/part.h").exists())
        self.assertTrue((self.out / "notes.txt").exists())
        # A plain program in the place of an application.
        manifest = project / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace("gui = true\n", ""), encoding="utf-8")
        self.install(project)
        self.assertFalse((self.out / "app.app/Contents/MacOS").exists())
        self.assertTrue((self.out / "bin/levels/three.txt").exists())

    def test_another_member_keeps_what_it_has(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n', **{
                f"{name}/{file}": text for name in ("one", "two") for file, text in {
                    "mud.toml": f'[package]\nname = "{name}"\nversion = "1.0.0"\n\n[[bin]]\nname = "{name}"\n'
                                'main = "src/main.cpp"\nfiles = ["words.txt"]\n',
                    "src/main.cpp": "int main() {}\n", "words.txt": "x"}.items()}})
        (root / "two/words.txt").unlink()
        two = root / "two/mud.toml"
        two.write_text(two.read_text(encoding="utf-8").replace('files = ["words.txt"]\n', ""), encoding="utf-8")
        self.install(root, "-p", "one")
        self.install(root, "-p", "two")
        self.install(root, "-p", "two")
        self.assertTrue((self.out / "bin/one" if os.name != "nt" else self.out / "bin/one.exe").exists())
        self.assertTrue((self.out / "bin/words.txt").exists())


class SharedOfTheStore(InstallCase):
    def test_a_program_with_a_shared_library(self):
        """raft loads otter, which the program does not know of."""
        index = {}
        for name in ("otter", "raft"):
            url, rev = self.lib_repo(f"sh-{name}")
            index[name] = {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}
        self.registry(index)
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        f'raft = {{ version = "*", {ASKED} }}\notter = {{ version = "*", {ASKED} }}\n',
            "src/main.cpp": '#include <raft.h>\n#include <cstdio>\n'
                            'int main() { std::printf("%d\\n", raft_answer()); }\n'})
        ran = self.install(project)
        folder = "bin/" if WINDOWS else "lib/app/"
        self.assertRegex(ran.err, rf"Installing {folder}\S*otter\S*: a shared library, loaded from there")
        copies = {name for name in self.installed() if "otter" in name or "raft" in name}
        self.assertTrue(copies)
        self.assertTrue(all(name.startswith(folder) for name in copies), msg=copies)
        self.away(project, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("app" + EXE)), "142\n")

    def test_a_member_whose_library_loads_it(self):
        """The program's own mud.toml does not name the library, and it is loaded all the same."""
        url, rev = self.lib_repo("sh-otter")
        self.registry({"otter": {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}})
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["core", "tool"]\n',
            "core/mud.toml": '[package]\nname = "core"\nversion = "1.0.0"\n\n[dependencies]\n'
                             f'otter = {{ version = "*", {ASKED} }}\n',
            "core/include/core.hpp": "#pragma once\nint core();\n",
            "core/src/core.cpp": "#include <core.hpp>\n#include <otter.h>\nint core() { return otter_answer(); }\n",
            "tool/mud.toml": '[package]\nname = "tool"\nversion = "1.0.0"\n\n'
                             '[dependencies]\ncore = { path = "../core" }\n',
            "tool/src/main.cpp": '#include <core.hpp>\n#include <cstdio>\n'
                                 'int main() { std::printf("%d\\n", core()); }\n'})
        self.install(root / "tool")
        self.away(root, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("tool" + EXE)), "42\n")


class ForCMake(InstallCase):
    def test_a_library_for_cmake(self):
        """Debug and release in one prefix, moved; a user of each build type."""
        project = self.make_project("greet", GREET)
        ran = self.install(project)
        self.assertIn("  Installing include/greet/ (1 file)\n", ran.err)
        self.assertEqual(self.installed(), {
            STATIC.format("greet"), "include/greet/greet.hpp", "lib/pkgconfig/greet.pc",
            *(f"lib/cmake/greet/greet{end}.cmake"
              for end in ("Config", "ConfigVersion", "Targets", "Targets-release")),
            "share/licenses/greet/COPYING"})
        self.assertMovable()
        self.install(project, "--profile", "dev")
        self.assertLessEqual({STATIC.format("greetd"), "lib/pkgconfig/greetd.pc",
                              "lib/cmake/greet/greetTargets-debug.cmake"}, self.installed())
        for path in list(self.out.rglob("*greetd.*")):  # debug information names the sources
            if path.suffix != ".pc":
                shutil.move(path, self.tmp / path.name)
        self.assertMovable()
        shutil.move(self.tmp / Path(STATIC.format("greetd")).name, self.out / STATIC.format("greetd"))
        for folder in (project, self.home):
            folder.rename(folder.with_name(folder.name + "-away"))
        prefix = f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}"
        for build_type in ("Release", "Debug"):
            build = self.cmake("consumer", self.consumer(), prefix, build_type=build_type)
            self.assertEqual(self.start(build / ("app" + EXE)), "good day 42\n")
        said = self.cmake("newer", self.consumer("find_package(greet 2 REQUIRED)\n"), prefix, works=False)
        self.assertIn("1.2.0", said)


# Classes run side by side: the slowest tests have one each.
class SharedForCMake(InstallCase):
    def test_a_shared_library(self):
        files = dict(GREET)
        files["mud.toml"] = files["mud.toml"].replace("[lib]\n", '[lib]\ntype = "shared"\n')
        files["build.cmake"] = ("set_target_properties(greet PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON "
                                "SOVERSION 1 VERSION 1.2.0)\n")
        files["src/bin/tool.cpp"] = CONSUMER
        project = self.make_project("greet", files)
        self.install(project)
        self.away(project, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("tool" + EXE)), "good day 42\n")
        build = self.cmake("consumer", self.consumer(), f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}")
        path = {"PATH": f"{self.out / 'bin'}{os.pathsep}{os.environ['PATH']}"} if WINDOWS else {}
        self.assertEqual(self.start(build / ("app" + EXE), env=path), "good day 42\n")


class WithDependencies(InstallCase):
    def with_dependencies(self):
        """greet links raft, which brings otter, and pike, whose package mud wrote."""
        index = {}
        for name in ("otter", "raft", "pike"):
            url, rev = self.lib_repo(f"sh-{name}")
            index[name] = {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}
        self.registry(index)
        files = dict(GREET)
        files["mud.toml"] += '\n[dependencies]\nraft = "*"\npike = "*"\n'
        files["src/greet.cpp"] = ("#include <greet/greet.hpp>\n#include <raft.h>\n#include <pike.h>\n"
                                  "int greet_answer() { return raft_answer() + pike_answer(); }\n")
        files["tests/greet.cpp"] = "int main() {}\n"
        return self.make_project("greet", files)

    def test_dependencies_are_found_where_the_user_has_them(self):
        project = self.with_dependencies()
        self.install(project)
        config = (self.out / "lib/cmake/greet/greetConfig.cmake").read_text()
        self.assertIn('find_dependency("raft")', config)
        self.assertNotIn("otter", config)  # raft's own package looks for it
        self.assertNotIn("otter", (self.out / "lib/cmake/greet/greetTargets.cmake").read_text())
        self.assertMovable()
        self.away(project, self.home)
        theirs = self.tmp / "theirs"
        for name in ("sh-otter", "sh-raft"):
            self.plain_library(name, theirs)
        prefixes = f"-DCMAKE_PREFIX_PATH={self.out.as_posix()};{theirs.as_posix()}"
        said = self.cmake("lacking", self.consumer(), prefixes, works=False)
        self.assertIn("it needs pike 1.4.2, which was not found", said)
        self.plain_library("sh-pike", theirs)
        build = self.cmake("consumer", self.consumer(), prefixes)
        self.assertEqual(self.start(build / ("app" + EXE)), "good day 172\n")


    def test_a_library_that_only_the_sources_use(self):
        """build.cmake takes it off what the users link, as docs/ship.md says."""
        project = self.with_dependencies()
        # In a shared library pike is inside: nobody else needs it.
        text = (project / "mud.toml").read_text().replace("[lib]\n", '[lib]\ntype = "shared"\n')
        (project / "mud.toml").write_text(text)
        (project / "build.cmake").write_text(
            "get_target_property(links greet INTERFACE_LINK_LIBRARIES)\n"
            "list(REMOVE_ITEM links pike::pike)\n"
            'set_target_properties(greet PROPERTIES INTERFACE_LINK_LIBRARIES "${links}")\n'
            "set_target_properties(greet PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)\n")
        self.install(project)
        for file in ("lib/cmake/greet/greetConfig.cmake", "lib/cmake/greet/greetTargets.cmake",
                     "lib/pkgconfig/greet.pc"):
            self.assertNotIn("pike", (self.out / file).read_text(), msg=file)
        self.assertIn('find_dependency("raft")', (self.out / "lib/cmake/greet/greetConfig.cmake").read_text())


class NotBuiltByMud(InstallCase):
    def test_a_library_of_this_machine(self):
        """It is not copied, and mud says so; the users of the library find their own."""
        theirs = self.tmp / "theirs"
        self.plain_library("sh-otter", theirs)
        self.plain_library("sh-pike", theirs)
        entries = 'otter = { from-machine = true, find = ["otter"], targets = ["otter::otter"] }\n'
        if not WINDOWS:
            entries += 'pike = { from-machine = true, pkg-config = ["pike"] }\n'
            self.make_project("theirs/lib/pkgconfig", {
                "pike.pc": f"Name: pike\nDescription: pike\nVersion: 1\n"
                           f"Cflags: -I{theirs}/include\nLibs: -L{theirs}/lib -lpike\n"})
        files = dict(GREET)
        files["mud.toml"] += "\n[dependencies]\n" + entries
        files["src/greet.cpp"] = "#include <greet/greet.hpp>\n#include <otter.h>\n" + (
            "int greet_answer() { return otter_answer(); }\n" if WINDOWS else
            "#include <pike.h>\nint greet_answer() { return otter_answer() + pike_answer(); }\n")
        files["tests/greet.cpp"] = "int main() {}\n"
        found = {"CMAKE_PREFIX_PATH": str(theirs), "PKG_CONFIG_PATH": str(theirs / "lib/pkgconfig")}
        project = self.make_project("greet", files)
        self.install(project, env={**self.env(), **found})
        config = (self.out / "lib/cmake/greet/greetConfig.cmake").read_text()
        self.assertIn("find_dependency(otter)", config)
        self.away(project, self.home)
        prefixes = f"-DCMAKE_PREFIX_PATH={self.out.as_posix()};{theirs.as_posix()}"
        build = self.cmake("consumer", self.consumer(), prefixes)
        self.assertEqual(self.start(build / ("app" + EXE)), f"good day {42 if WINDOWS else 72}\n")

    def test_prebuilt_files_go_along(self):
        project = self.make_project("app", {
            "src/main.cpp": '#include <otter.h>\n#include <cstdio>\n'
                            'int main() { std::printf("%d\\n", otter_answer()); }\n'})
        vendor = project / "third_party/otter"
        self.plain_library("sh-otter", vendor, shared=True)
        libs = ("bin/otter.dll", "lib/otter.lib") if WINDOWS else \
            ("lib/libotter.dylib" if sys.platform == "darwin" else "lib/libotter.so",)
        (project / "mud.toml").write_text(
            '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
            f'otter = {{ path = "third_party/otter", libs = [{", ".join(map(repr, libs))}] }}\n'.replace("'", '"'))
        self.install(project)
        self.away(project, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("app" + EXE)), "42\n")

    @unittest.skipUnless(sys.platform == "darwin", "Apple's SDK is there only")
    def test_a_library_that_every_mac_has_is_not_named(self):
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'zlib = { from-machine = true, find = ["ZLIB"] }\n',
            "src/main.cpp": '#include <zlib.h>\nint main() { return zlibVersion()[0] == \'1\' ? 0 : 1; }\n'})
        ran = self.install(project)
        self.assertIn("isolated but for 1", ran.err)
        self.assertNotIn("Leaving", ran.err)
        self.start(self.out / "bin/app")

    @unittest.skipIf(WINDOWS, "a static library and one for a DLL have the same name there")
    def test_what_a_program_needs_of_this_machine(self):
        theirs = self.tmp / "theirs"
        self.plain_library("sh-otter", theirs, shared=True)
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'otter = { from-machine = true, find = ["otter"], targets = ["otter::otter"] }\n',
            "src/main.cpp": "#include <otter.h>\nint main() { return otter_answer() == 42 ? 0 : 1; }\n"})
        ran = self.install(project, env={**self.env(), "CMAKE_PREFIX_PATH": str(theirs)})
        self.assertIn(f"  Leaving otter out: it is this machine's ({theirs / 'lib'}), and has to be "
                      "installed wherever this is used\n".strip(), ran.err)
        self.assertEqual(self.installed(), {"bin/app"})


class ForOthers(InstallCase):
    @unittest.skipIf(WINDOWS, "pkg-config is seldom there")
    def test_a_library_for_pkg_config(self):
        pkg_config = shutil.which("pkg-config") or shutil.which("pkgconf")
        if not pkg_config:
            self.skipTest("this machine has no pkg-config")
        project = self.make_project("greet", GREET)
        self.install(project)
        self.away(project, self.home)
        main = self.make_project("main", {"main.cpp": CONSUMER}) / "main.cpp"
        env = {**os.environ, "PKG_CONFIG_PATH": str(self.out / "lib/pkgconfig")}
        asked = f'"{pkg_config}" --cflags --libs greet'
        program = self.tmp / "by-hand"
        # `eval`, for the quotes around a folder with a space, as in a makefile.
        built = subprocess.run(f'eval "c++ -std=c++17 \'{main}\' $({asked}) -o \'{program}\'"',
                               shell=True, env=env, capture_output=True, text=True)
        self.assertEqual(built.returncode, 0, msg=built.stderr)
        self.assertEqual(self.start(program), "good day 42\n")
        version = subprocess.run([pkg_config, "--modversion", "greet"], env=env, capture_output=True, text=True)
        self.assertEqual(version.stdout.strip(), "1.2.0")

    def test_headers_alone(self):
        project = self.make_project("greet", {
            "mud.toml": '[package]\nname = "greet"\nversion = "0.3.1"\n',
            "include/greet/greet.hpp": "#pragma once\ninline int greet_answer() { return 7; }\n"
                                       'inline const char* greet_word() { return "header"; }\n'})
        self.install(project)
        self.away(project, self.home)
        build = self.cmake("consumer", self.consumer("find_package(greet 0.3 REQUIRED)\n"),
                           f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}")
        self.assertEqual(self.start(build / ("app" + EXE)), "header 7\n")


class OtherRules(InstallCase):
    def test_links_and_the_tables_for_one_system_reach_the_users(self):
        """Of [build], which are private, and of [lib]; and a source that one system has."""
        part = ("#ifdef __APPLE__\n#include <CoreFoundation/CoreFoundation.h>\n"
                "int part() { return (int)CFStringGetLength(CFSTR(\"\")); }\n#elif defined(_WIN32)\n"
                "#include <winsock2.h>\nint part() { return (int)htonl(0); }\n"
                "#else\nint part() { return 0; }\n#endif\n")
        project = self.make_project("greet", {**GREET, "mud.toml": GREET["mud.toml"] + """links = ["Threads"]

[build.windows]
links = ["ws2_32"]

[build.macos]
links = ["-framework CoreFoundation"]
""", "src/part.cpp": part, "src/twice.m": "int twice(int n) { return n * 2; }\n",
            "src/greet.cpp": "#include <greet/greet.hpp>\n#include <thread>\nint part();\nint greet_answer() {\n"
                             "  int got = 0;\n  std::thread([&] { got = 42 + part(); }).join();\n  return got;\n}\n"})
        self.install(project)
        config = (self.out / "lib/cmake/greet/greetConfig.cmake").read_text()
        self.assertEqual(config.count("find_dependency(Threads)"), 1, msg=config)
        libs = re.search(r"^Libs: (.*)$", (self.out / "lib/pkgconfig/greet.pc").read_text(), re.M)[1]
        self.assertIn("-pthread", libs)
        if WINDOWS:
            self.assertIn("-lws2_32", libs)
        elif sys.platform == "darwin":
            self.assertIn("-Wl,-framework,CoreFoundation", libs)
        self.away(project, self.home)
        built = self.cmake("app", self.consumer(), f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}")
        self.assertEqual(self.start(built / ("app" + EXE)), "good day 42\n")

    def test_rules_of_build_cmake(self):
        """They come after mud's own, a helper library joins the export, and Threads is looked up."""
        files = dict(GREET)
        files["assets/logo.txt"] = "logo\n"
        files["helper.cpp"] = "int helper() { return 1; }\n"
        files["src/greet.cpp"] = ("#include <greet/greet.hpp>\nint helper();\n"
                                  "int greet_answer() { return 41 + helper(); }\n")
        files["build.cmake"] = """\
find_package(Threads REQUIRED)
add_library(helper STATIC "${MUD_PROJECT_DIR}/helper.cpp")
target_link_libraries(greet PRIVATE helper Threads::Threads)
install(TARGETS helper EXPORT greetTargets ARCHIVE DESTINATION lib)
install(DIRECTORY "${MUD_PROJECT_DIR}/assets" DESTINATION share/greet)
install(FILES "${MUD_PROJECT_DIR}/assets/logo.txt" DESTINATION share/licenses/greet RENAME COPYING)
"""
        project = self.make_project("greet", files)
        ran = self.install(project)
        self.assertNotIn("warning", ran.err)
        self.assertEqual((self.out / "share/greet/assets/logo.txt").read_text(), "logo\n")
        self.assertEqual((self.out / "share/licenses/greet/COPYING").read_text(), "logo\n")
        self.assertIn("find_dependency(Threads)", (self.out / "lib/cmake/greet/greetConfig.cmake").read_text())
        self.away(project, self.home)
        build = self.cmake("consumer", self.consumer(), f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}")
        self.assertEqual(self.start(build / ("app" + EXE)), "good day 42\n")

    def test_a_library_that_cannot_be_exported_still_builds(self):
        files = dict(GREET)
        files["helper.cpp"] = "int helper() { return 1; }\n"
        files["build.cmake"] = ('add_library(helper STATIC "${MUD_PROJECT_DIR}/helper.cpp")\n'
                                "target_link_libraries(greet PRIVATE helper)\n")
        project = self.make_project("greet", files)
        self.assertOk(self.mud("build", "--release", cwd=project))
        failed = self.mud("install", "--prefix", self.out, cwd=project)
        self.assertExit(failed, 1)
        self.assertIn('target "helper"', failed.err)
        self.assertOk(self.mud("build", "--release", cwd=project))


class Members(InstallCase):
    def test_a_workspace(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["core", "greet", "tool"]\n',
            "core/mud.toml": '[package]\nname = "core"\nversion = "1.0.0"\n',
            "core/include/core.hpp": "#pragma once\nint core();\n",
            "core/src/core.cpp": "#include <core.hpp>\nint core() { return 40; }\n",
            "greet/mud.toml": '[package]\nname = "greet"\nversion = "1.2.0"\n\n'
                              '[dependencies]\ncore = { path = "../core" }\n',
            "greet/include/greet/greet.hpp": GREET["include/greet/greet.hpp"].replace("GREET_WORD", '"space"'),
            "greet/src/greet.cpp": "#include <greet/greet.hpp>\n#include <core.hpp>\n"
                                   "int greet_answer() { return core() + 2; }\n",
            "tool/mud.toml": '[package]\nname = "tool"\nversion = "1.0.0"\n\n'
                             '[dependencies]\ngreet = { path = "../greet" }\n',
            "tool/src/main.cpp": CONSUMER})
        ran = self.install(root, "-p", "tool")
        self.assertIn(f"Installing `tool` in {self.out}\n", ran.err)
        self.assertEqual(self.installed(), {"bin/tool" + EXE})
        self.install(root / "greet")
        self.assertIn(STATIC.format("core"), self.installed())  # greet's package looks it up
        self.assertIn('find_dependency("core")', (self.out / "lib/cmake/greet/greetConfig.cmake").read_text())
        self.assertMovable()
        self.away(root, self.home)
        self.assertEqual(self.start(self.out / "bin" / ("tool" + EXE)), "space 42\n")
        build = self.cmake("consumer", self.consumer(), f"-DCMAKE_PREFIX_PATH={self.out.as_posix()}")
        self.assertEqual(self.start(build / ("app" + EXE)), "space 42\n")


class OfCMakeProjects(InstallCase):
    def test_a_cmake_project(self):
        cmake = "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES CXX)\nadd_executable(app main.cpp)\n"
        project = self.make_project("app", {"CMakeLists.txt": cmake, "main.cpp": HELLO["src/main.cpp"]})
        failed = self.mud("install", "--prefix", self.out, cwd=project)
        self.assertExit(failed, 1)
        self.assertIn("the CMake files of `app` install nothing", failed.err)
        (project / "CMakeLists.txt").write_text(cmake + "install(TARGETS app)\n")
        self.install(project)
        self.assertEqual(self.installed(), {"bin/app" + EXE})

    def test_a_cmake_project_with_a_shared_library(self):
        """Its own rules say what goes along; mud says what they leave behind."""
        url, rev = self.lib_repo("sh-otter")
        self.registry({"otter": {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}})
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        f'otter = {{ version = "*", {ASKED} }}\n\n[cmake]\nroot = "CMakeLists.txt"\n',
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C CXX)\n"
                              "find_package(otter REQUIRED)\nadd_executable(app main.cpp)\n"
                              "target_link_libraries(app PRIVATE otter::otter)\ninstall(TARGETS app)\n",
            "main.cpp": "#include <otter.h>\nint main() { return otter_answer() == 42 ? 0 : 1; }\n"})
        self.assertRegex(self.install(project).err, r"warning: the shared library `\S+` of otter is not installed")


if __name__ == "__main__":
    unittest.main()
