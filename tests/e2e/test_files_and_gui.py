"""Files beside a program, and programs with windows: `files` and `gui` of a [[bin]].
docs/contracts/manifest.md, "Files beside a program" and "A program with windows"; install.md."""

import plistlib
import shutil
import struct
import subprocess
import sys
import unittest

from mudtest import MudTestCase

WINDOWS = sys.platform == "win32"
MACOS = sys.platform == "darwin"
EXE = ".exe" if WINDOWS else ""
DEV = ".mud/build/dev/bin/"

PACKAGE = '[package]\nname = "{}"\nversion = "1.2.0"\n'
BIN = '\n[[bin]]\nname = "{0}"\nmain = "src/{0}.cpp"\n'

# Says what is in the file beside it, and ends with 7.
READER = """#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
int main(int, char** argv) {
  std::ifstream in(std::filesystem::path(argv[0]).parent_path() / "assets" / "deep" / "word.txt");
  std::string word;
  if (!std::getline(in, word)) return 3;
  std::puts(word.c_str());
  return 7;
}
"""


class Case(MudTestCase):
    def reader(self, rest="", **files):
        return self.make_project("hello", {
            "mud.toml": PACKAGE.format("hello") + BIN.format("hello") + 'files = ["data/assets"]\n' + rest,
            "src/hello.cpp": READER, "data/assets/deep/word.txt": "good day\n", **files})

    def start(self, program, says=None, code=0):
        """From a folder that has nothing to do with it."""
        ran = subprocess.run([str(program)], cwd=self.home, capture_output=True, text=True, timeout=60)
        self.assertEqual(ran.returncode, code, msg=repr(ran))
        if says is not None:
            self.assertEqual(ran.stdout, says)

    def install_away(self, project, *args):
        """Installs, and takes the project and what is installed elsewhere. Gives its new place."""
        ran = self.mud("install", "--prefix", self.tmp / "out", *args, cwd=project)
        self.assertOk(ran)
        project.rename(self.tmp / "gone")
        return ran.err, (self.tmp / "out").rename(self.tmp / "moved here")

    def subsystem(self, program):
        """Of a Windows program: 2 with windows, 3 with a console."""
        data = program.read_bytes()
        header = struct.unpack_from("<I", data, 0x3C)[0]
        return struct.unpack_from("<H", data, header + 24 + 68)[0]


class Files(Case):
    def test_a_program_finds_them_wherever_it_is_started(self):
        project = self.reader()
        ran = self.mud("run", cwd=project / "src")
        self.assertExit(ran, 7)
        self.assertEqual(ran.out, "good day\n")
        self.assertIn(f"     Running {DEV}hello\n", ran.err)
        self.start(project / DEV / f"hello{EXE}", "good day\n", 7)

        # Edited: copied again, and nothing else is done.
        (project / "data/assets/deep/word.txt").write_text("good night, all\n")
        built = self.mud("build", cwd=project)
        self.assertOk(built)
        self.assertNotIn("Linking", built.err)
        self.start(project / DEV / f"hello{EXE}", "good night, all\n", 7)

        said, out = self.install_away(project)
        self.assertIn("  Installing bin/assets/ (1 file)\n", said)
        self.start(out / f"bin/hello{EXE}", "good night, all\n", 7)

    def test_a_test_finds_them_too(self):
        project = self.reader(**{"tests/words.cpp": READER.replace("return 7", "return 0")})
        self.assertOk(self.mud("test", cwd=project))

    def test_files_of_one_system(self):
        project = self.make_project("hello", {
            "mud.toml": PACKAGE.format("hello") + BIN.format("hello") +
                        '[bin.windows]\nfiles = ["w.txt"]\n[bin.unix]\nfiles = ["u.txt"]\n',
            "src/hello.cpp": "int main() {}\n", "w.txt": "", "u.txt": ""})
        self.assertOk(self.mud("build", cwd=project))
        self.assertEqual((project / DEV / "w.txt").exists(), WINDOWS)
        self.assertEqual((project / DEV / "u.txt").exists(), not WINDOWS)
        # A mistake is one on every system.
        (project / ("u.txt" if WINDOWS else "w.txt")).unlink()
        ran = self.mud("build", cwd=project)
        self.assertExit(ran, 2)
        self.assertIn("`files` of executable `hello` names what does not exist", ran.err)

    def test_the_members_of_a_workspace(self):
        member = lambda name, word: {
            f"{name}/mud.toml": PACKAGE.format(name) + BIN.format(name) + f'files = ["{word}.txt"]\n',
            f"{name}/src/{name}.cpp": "int main() {}\n", f"{name}/{word}.txt": word}
        project = self.make_project("both", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n', **member("one", "a"), **member("two", "b")})
        self.assertOk(self.mud("build", cwd=project))
        self.assertOk(self.mud("build", "-p", "one", cwd=project))
        self.assertTrue((project / DEV / "a.txt").exists() and (project / DEV / "b.txt").exists())
        self.assertOk(self.mud("install", "-p", "one", "--prefix", self.tmp / "out", cwd=project))
        self.assertTrue((self.tmp / "out/bin/a.txt").exists())
        self.assertFalse((self.tmp / "out/bin/b.txt").exists())


class Names(Case):
    def test_a_name_with_capitals_and_one_that_build_cmake_gives(self):
        project = self.make_project("nes", {
            "mud.toml": PACKAGE.format("nes") + BIN.format("SimpleNES") + 'files = ["keys.conf"]\n',
            "src/SimpleNES.cpp": "int main() { return 5; }\n", "keys.conf": ""})
        ran = self.mud("run", cwd=project)
        self.assertExit(ran, 5)
        self.assertIn(f"Running {DEV}SimpleNES\n", ran.err)
        (project / "build.cmake").write_text(
            'set_target_properties(bin_SimpleNES PROPERTIES OUTPUT_NAME "nes-2"\n'
            '  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/elsewhere")\n')
        ran = self.mud("run", cwd=project)
        self.assertExit(ran, 5)
        self.assertIn("Running .mud/build/dev/elsewhere/nes-2\n", ran.err)
        self.assertTrue((project / ".mud/build/dev/elsewhere/keys.conf").exists())
        self.assertFalse((project / DEV / "keys.conf").exists())


class Gui(Case):
    def test_it_is_started_and_installed_on_each_system(self):
        rest = "gui = true\n" + ('[bin.macos]\nfiles = ["art/hello.icns"]\n' + BIN.format("plain"))
        project = self.reader(rest, **{"art/hello.icns": "icns", "src/plain.cpp": "int main() {}\n"})
        ran = self.mud("run", "--bin", "hello", cwd=project)
        self.assertExit(ran, 7)
        self.assertEqual(ran.out, "good day\n")
        inside = "hello.app/Contents/MacOS/hello" if MACOS else "hello"
        self.assertIn(f"     Running {DEV}{inside}\n", ran.err)
        self.start(project / DEV / (inside + EXE), "good day\n", 7)
        if WINDOWS:
            self.assertEqual(self.subsystem(project / DEV / "hello.exe"), 2)
            self.assertEqual(self.subsystem(project / DEV / "plain.exe"), 3)
        if MACOS:
            plist = project / DEV / "hello.app/Contents/Info.plist"
            subprocess.run(["plutil", "-lint", plist], check=True, capture_output=True)
            said = plistlib.loads(plist.read_bytes())
            self.assertEqual(
                [said[key] for key in ("CFBundleName", "CFBundleExecutable", "CFBundleIdentifier",
                                       "CFBundleShortVersionString", "CFBundleIconFile")],
                ["hello", "hello", "local.hello", "1.2.0", "hello.icns"])

        said, out = self.install_away(project)
        self.assertIn("  Installing hello.app\n" if MACOS else "  Installing bin/assets/ (1 file)\n", said)
        self.assertIn("  Installing bin/plain", said)
        self.start(out / (inside if MACOS else f"bin/hello{EXE}"), "good day\n", 7)
        if MACOS:  # as it has to be for anybody else's machine
            subprocess.run(["codesign", "-s", "-", "-f", out / "hello.app"], check=True, capture_output=True)
            subprocess.run(["codesign", "--verify", "--strict", "--deep", out / "hello.app"], check=True)

    @unittest.skipUnless(WINDOWS, "where a program is started differs on Windows alone")
    def test_win_main_and_wmain(self):
        project = self.make_project("win", {
            "mud.toml": PACKAGE.format("win") + "".join(
                BIN.format(name) + "gui = true\n" for name in ("narrow", "wide", "wmain")),
            "src/narrow.cpp": "#include <windows.h>\n"
                              "int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) { return 4; }\n",
            "src/wide.cpp": "#include <windows.h>\n"
                            "int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) { return 5; }\n",
            "src/wmain.cpp": "int wmain(int count, wchar_t**) { return 5 + count; }\n"})
        self.assertOk(self.mud("build", cwd=project))
        for name, code in (("narrow", 4), ("wide", 5), ("wmain", 6)):
            self.start(project / DEV / f"{name}.exe", code=code)
            self.assertEqual(self.subsystem(project / DEV / f"{name}.exe"), 2)

    @unittest.skipUnless(MACOS, "bundles")
    def test_what_build_cmake_makes_of_a_bundle(self):
        project = self.reader("gui = true\n", **{"build.cmake":
            'set_target_properties(bin_hello PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "Hello there")\n'})
        self.assertExit(self.mud("run", cwd=project), 7)
        plist = plistlib.loads((project / DEV / "hello.app/Contents/Info.plist").read_bytes())
        self.assertEqual(plist["CFBundleName"], "Hello there")
        # No bundle after all: a program like any other.
        (project / "build.cmake").write_text("set_target_properties(bin_hello PROPERTIES MACOSX_BUNDLE OFF)\n")
        ran = self.mud("run", cwd=project)
        self.assertExit(ran, 7)
        self.assertIn(f"Running {DEV}hello\n", ran.err)
        said, out = self.install_away(project)
        self.start(out / "bin/hello", "good day\n", 7)
        self.assertFalse((out / "hello.app").exists())


class GuiWithLibraries(Case):
    def test_it_brings_its_shared_libraries(self):
        """Those of the store, and the project's own."""
        url, rev = self.lib_repo("sh-otter")
        self.registry({"otter": {"version": "1.4.2", "git": url, "tag": "v1", "rev": rev}})
        export = "__declspec(dllexport)" if WINDOWS else ""
        project = self.make_project("view", {
            "mud.toml": PACKAGE.format("view") + '\n[lib]\ntype = "shared"\n' + BIN.format("viewer") +
                        'gui = true\n\n[dependencies]\notter = { version = "*", options = '
                        "{ BUILD_SHARED_LIBS = true, CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true } }\n",
            "src/view.cpp": f"#include <otter.h>\n{export} int seen() {{ return otter_answer(); }}\n",
            "src/viewer.cpp": "int seen();\nint main() { return seen() == 42 ? 7 : 1; }\n"})
        self.assertExit(self.mud("run", cwd=project), 7)
        said, out = self.install_away(project)
        shutil.move(self.home, self.tmp / "home-away")
        self.home.mkdir()
        if MACOS:  # whole in itself
            self.assertIn("  Installing viewer.app\n", said)
            (out / "viewer.app").rename(self.tmp / "viewer.app")
            shutil.rmtree(out)
            self.start(self.tmp / "viewer.app/Contents/MacOS/viewer", code=7)
        else:
            self.start(out / f"bin/viewer{EXE}", code=7)


class Ports(Case):
    """The shape of real projects whose build.cmake had these lines (docs/notes/files-and-windows.md),
    now without one."""

    def test_raylib_game_template(self):
        """Two lines: its resources beside it."""
        project = self.make_project("raylib-game", {
            "mud.toml": PACKAGE.format("raylib-game") +
                        '\n[[bin]]\nname = "raylib_game"\nmain = "src/raylib_game.c"\n'
                        'sources = ["src/screen_*.c"]\nfiles = ["src/resources"]\n',
            "src/raylib_game.c": "int screen(void);\nint main(void) { return screen(); }\n",
            "src/screen_title.c": "int screen(void) { return 0; }\n", "src/resources/mecha.png": "x"})
        self.assertOk(self.mud("run", cwd=project))
        self.assertTrue((project / DEV / "resources/mecha.png").exists())

    def test_cppcheck(self):
        """Three lines: three folders beside it."""
        project = self.make_project("cppcheck", {
            "mud.toml": PACKAGE.format("cppcheck") + '\n[lib]\nsources = ["lib/*.cpp"]\ninclude = ["lib"]\n'
                        '\n[[bin]]\nname = "cppcheck"\nmain = "cli/main.cpp"\nfiles = ["addons", "cfg", "platforms"]\n',
            "lib/check.h": "int check();\n", "lib/check.cpp": '#include "check.h"\nint check() { return 0; }\n',
            "cli/main.cpp": "#include <check.h>\nint main() { return check(); }\n",
            "addons/misra.py": "", "cfg/std.cfg": "", "platforms/unix64.xml": ""})
        self.assertOk(self.mud("install", "--prefix", self.tmp / "out", cwd=project))
        self.assertTrue((self.tmp / "out/bin/cfg/std.cfg").exists())

    def test_julius(self):
        """Nineteen lines: a bundle with its icon and version on macOS, no console on Windows."""
        project = self.make_project("julius", {
            "mud.toml": PACKAGE.format("julius") + '\n[[bin]]\nname = "julius"\nmain = "src/platform/julius.c"\n'
                        'gui = true\nfiles = ["res/maps"]\n\n[bin.macos]\nfiles = ["res/julius.icns"]\n',
            "src/platform/julius.c": "int main(void) { return 0; }\n",
            "res/maps/Valentia.map": "", "res/julius.icns": "x"})
        self.assertOk(self.mud("run", cwd=project))


if __name__ == "__main__":
    unittest.main()
