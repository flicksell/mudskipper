"""What mud shows in a console window of Windows, and folders whose names are not ASCII: a new
console has a code page that is not UTF-8, in which the compiler writes the paths of headers."""

import ctypes
import re
import subprocess
import sys
import time
import unittest

import mudtest
from mudtest import MudTestCase

FOLDER = "José Núñez's Gâme (new)"


@unittest.skipUnless(sys.platform == "win32", "a console of Windows")
class WindowsConsole(MudTestCase):
    def setUp(self):
        super().setUp()
        self.home = self.tmp / "José é" / "mud"  # as it is below the folder of such a user
        self.home.mkdir(parents=True)

    def show(self, line, cwd, **given):
        import windows_screen

        env = self.env()
        env.pop("NO_COLOR")
        line = line.replace("mud ", f'"{mudtest.MUD_BINARY}" ')
        shown = windows_screen.show(f'cmd.exe /d /s /c "{line}"', cwd=cwd, env=env, timeout=300, **given)
        self.assertFalse(shown.timed_out, msg=repr(shown))
        return shown

    def assertReadable(self, shown):
        self.assertNotRegex(shown.text, "\x1b|←|├|\ufffd", msg=repr(shown))

    def app(self, **files):
        return self.make_project(FOLDER, {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n' + files.pop("dependencies", ""),
            "include/app/value.hpp": "#pragma once\ninline int value() { return 1; }\n",
            "src/main.cpp": '#include <app/value.hpp>\n#include <cstdio>\n'
                            'int main() { std::printf("value=%d\\n", value()); }\n',
            **files})

    def test_colours_and_letters_are_shown_and_the_console_is_left_as_it_was(self):
        proj = self.app()
        shown = self.show("chcp 437 >nul & mud run & chcp", proj)
        self.assertReadable(shown)
        self.assertIn(" Configuring app v0.1.0 (dev)\n", shown.text, msg=repr(shown))
        self.assertIn("value=1", shown.text, msg=repr(shown))
        self.assertRegex(shown.text.splitlines()[-1], r"\b437$", msg=repr(shown))

        (proj / "src" / "main.cpp").write_text("int main() { return missing; }\n", encoding="utf-8")
        shown = self.show("mud build", proj)
        self.assertEqual(shown.code, 1, msg=repr(shown))
        self.assertReadable(shown)
        self.assertIn("FAILED: src/main.cpp.obj\n", shown.text, msg=repr(shown))
        self.assertIn(f"{FOLDER}\\src\\main.cpp", shown.text, msg=repr(shown))

    def test_the_start_of_a_long_output_is_kept(self):
        shown = self.show("(for /l %i in (1,1,700) do @echo line %i) & echo " + "x" * 400, self.tmp)
        lines = shown.text.splitlines()
        self.assertEqual(lines[:700], [f"line {at}" for at in range(1, 701)], msg=repr(shown)[-2000:])
        self.assertEqual(lines[700], "x" * 400)

    def test_a_program_of_the_user_has_the_code_page_that_the_console_had(self):
        proj = self.app(**{"src/main.cpp": "#include <cstdio>\n#include <windows.h>\n"
                                           'int main() { std::printf("page=%u\\n", GetConsoleOutputCP()); }\n'})
        shown = self.show("chcp 850 >nul & mud run", proj)
        self.assertIn("page=850", shown.text, msg=repr(shown))

    def test_a_link_command_that_goes_into_a_file_finds_the_objects_in_such_a_folder(self):
        # Too long for a command line: the linker reads the file in the machine's code page.
        if self.cmake_version() < (4, 2):
            self.skipTest("CMake before 4.2 cannot be told the name of an object")
        parts = {f"parts/a_source_with_a_long_name_{at}.cpp": f"int part{at}() {{ return {at}; }}\n" for at in range(120)}
        table = '\n[[bin]]\nname = "app"\nmain = "src/main.cpp"\nsources = ["parts/*.cpp"]\n'
        for name, folder in (("large", self.app(dependencies=table, **parts)), ("R&D é", self.tmp / "R&D é")):
            if not folder.exists():
                folder.mkdir()
                self.assertOk(self.mud("init", "--name", "small", cwd=folder))
            ran = self.mud("run", cwd=folder)
            self.assertOk(ran)
            self.assertIn("Building CXX object src\\main.cpp.obj\n", ran.err, msg=f"{name}: {ran!r}")

    def test_a_header_in_such_a_folder_is_seen_to_change_and_not_to_change(self):
        proj = self.app()
        self.assertIn("value=1", self.show("mud run", proj).text)
        again = self.show("mud run", proj)
        self.assertNotIn("Building", again.text, msg=repr(again))
        time.sleep(1.1)
        (proj / "include/app/value.hpp").write_text("#pragma once\ninline int value() { return 2; }\n",
                                                    encoding="utf-8")
        changed = self.show("mud run", proj)
        self.assertIn("value=2", changed.text, msg=repr(changed))

    def test_a_library_is_built_in_such_a_per_user_folder(self):
        url, _ = self.lib_repo("basic-leaf")
        proj = self.app(
            dependencies=f'[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n',
            **{"src/main.cpp": '#include "basic_leaf.hpp"\nint main() { return basic_leaf_value() == 0; }\n'})
        shown = self.show("mud run", proj)
        self.assertEqual(shown.code, 0, msg=repr(shown))
        self.assertReadable(shown)
        self.assertEqual(len(self.entries("basic-leaf")), 1)
        # And without a console, whose code page mud could set: the compiler then has one of its own.
        other_home = self.home.with_name("mud 2")
        other_home.mkdir()
        env = dict(self.env(), MUD_HOME=str(other_home))
        done = subprocess.run([str(mudtest.MUD_BINARY), "build"], cwd=proj, env=env, capture_output=True,
                              encoding="utf-8", errors="replace", timeout=300,
                              creationflags=subprocess.DETACHED_PROCESS)
        self.assertEqual(done.returncode, 0, msg=done.stderr)

    def test_ctrl_c_ends_a_build_and_the_next_one_carries_on(self):
        proj = self.make_project("slow", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(slow NONE)\n"
                              "add_custom_command(OUTPUT slow.txt\n"
                              "  COMMAND ${CMAKE_COMMAND} -E touch started\n"
                              "  COMMAND ${CMAKE_COMMAND} -E sleep 30\n"
                              "  COMMAND ${CMAKE_COMMAND} -E touch slow.txt)\n"
                              "add_custom_target(slow ALL DEPENDS slow.txt)\n",
        })
        start = time.monotonic()
        shown = self.show("mud build", proj, interrupt_at=str(proj / ".mud/build/dev/started"))
        self.assertLess(time.monotonic() - start, 25, msg=f"{self.env().get('MUD_NINJA')}: {shown!r}")
        self.assertNotEqual(shown.code, 0, msg=repr(shown))
        self.assertNotIn("error:", shown.text, msg=repr(shown))
        cmake = proj / "CMakeLists.txt"
        cmake.write_text(re.sub("sleep 30", "sleep 0", cmake.read_text(encoding="utf-8")), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))

    def test_a_clean_that_a_program_stops_names_it_and_the_next_build_works(self):
        proj = self.app(**{"src/main.cpp": "#include <cstdio>\nint main() { std::puts(\"up\"); std::fflush(stdout); "
                                           "std::getchar(); }\n"})
        self.assertOk(self.mud("build", cwd=proj))
        running = subprocess.Popen([str(proj / ".mud/build/dev/bin/app.exe")], stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE)
        try:
            running.stdout.readline()
            (proj / "src" / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
            built = self.mud("build", cwd=proj)
            self.assertExit(built, 1)
            self.assertIn("app.exe` is in use: end it if it still runs, and build again\n", built.err, msg=repr(built))
            self.assertNotIn("link.exe", built.err, msg=repr(built))
            cleaned = self.mud("clean", cwd=proj)
            self.assertExit(cleaned, 1)
            self.assertRegex(cleaned.err, r"error: cannot remove .*\\bin\\app\.exe: ", msg=repr(cleaned))
            self.assertIn("  help: a program has it open: ", cleaned.err, msg=repr(cleaned))
        finally:
            running.kill()
            running.communicate()
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("CMake Error", again.err, msg=repr(again))

    def test_a_file_that_another_program_holds_ends_the_build_with_its_name(self):
        import windows_screen

        proj = self.app()
        self.assertOk(self.mud("build", cwd=proj))
        kernel = windows_screen._kernel()
        for name in ("build/dev/build.ninja", "build/dev/.ninja_log", "build/dev/.ninja_deps", "lock"):
            with self.subTest(name):
                (proj / f"src/{re.sub('[^a-z]', '_', name)}.cpp").write_text("int more();\n", encoding="utf-8")
                held = kernel.CreateFileW(str(proj / ".mud" / name), 0x80000000, 1, None, 3, 0, None)
                try:
                    built = self.mud("build", cwd=proj, timeout=60)
                finally:
                    kernel.CloseHandle(ctypes.c_void_p(held))
                self.assertExit(built, 1)
                self.assertRegex(built.err, rf"error: cannot write .*\\{re.escape(name.split('/')[-1])}: ", msg=repr(built))
                self.assertIn("  help: a program has it open: ", built.err, msg=repr(built))
                self.assertOk(self.mud("build", cwd=proj))

    def test_a_folder_whose_name_has_the_characters_of_cmd(self):
        for folder in ("R&D 100% done", "a ^caret"):
            with self.subTest(folder):
                proj = self.make_project(folder, {
                    "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n',
                    "src/main.cpp": "#include <cstdio>\nint value();\nint main() { std::printf(\"value=%d\\n\", value()); }\n",
                    "src/value.cpp": "int value() { return 1; }\n",
                    "tests/value.cpp": "int value();\nint main() { return value() - 1; }\n"})
                run = self.mud("run", cwd=proj)
                self.assertOk(run)
                self.assertIn("value=1", run.out, msg=repr(run))
                self.assertOk(self.mud("test", cwd=proj))
                again = self.mud("build", cwd=proj)
                self.assertNotIn("Building", again.err, msg=repr(again))

    def test_what_ended_a_program_or_a_test_is_said_and_no_window_waits(self):
        violation, overflow = "an access violation (0xC0000005)", "a stack overflow (0xC00000FD)"
        aborted = "abort(), as after an exception that nothing catches or a failed assert (0xC0000409)"
        ways = {
            "violation": (violation, "int* volatile p = nullptr; *p = 1;"),
            "overflow": (overflow, "std::printf(\"%d\", deeper(argc));"),
            "aborts": (aborted, "std::abort();"),
            "thrown": (aborted, 'throw std::runtime_error("no");'),
            "asserts": (aborted, "assert(argc == 99);")}
        head = ("#include <cassert>\n#include <cstdio>\n#include <cstdlib>\n#include <stdexcept>\n"
                "int deeper(int n) { volatile char room[4096] = {}; room[0] = char(n); return deeper(n + 1) + room[0]; }\n")
        files = {}
        for name, (_, code) in ways.items():
            for file in (f"src/bin/{name}.cpp", f"tests/{name}.cpp"):
                files[file] = f"{head}int main(int argc, char**) {{ (void)argc; {code} return 0; }}\n"
        proj = self.make_project("ends", {
            "mud.toml": '[package]\nname = "ends"\nversion = "0.1.0"\n[build]\nwarnings = "none"\n',
            "tests/fine.cpp": "int main() {}\n", "tests/one.cpp": "int main() { return 1; }\n", **files})
        for profile in ([], ["--release"]):
            for name, (by, _) in ways.items():
                if profile and name in ("overflow", "asserts"):  # the optimiser and NDEBUG leave nothing of them
                    continue
                with self.subTest(name, profile=profile):
                    ran = self.mud("run", *profile, "--bin", name, cwd=proj, timeout=300)
                    self.assertNotEqual(ran.code, 0, msg=repr(ran))
                    # A stack that runs out can pass its guard page, and Windows then calls it an
                    # access violation: either is a true account of this program.
                    said = f"(?:{re.escape(violation)}|{re.escape(overflow)})" if name == "overflow" else re.escape(by)
                    self.assertRegex(ran.err, rf"(?m)^error: `\.mud/build/\w+/bin/{name}(\.exe)?` was ended by {said}\n",
                                     msg=repr(ran))
        tested = self.mud("test", cwd=proj, timeout=300)
        self.assertExit(tested, 1)
        self.assertIn("argc == 99", tested.out + tested.err, msg=repr(tested))
        self.assertIn("6 tests failed out of 7", tested.out + tested.err, msg=repr(tested))
        for name in ("violation", "overflow"):
            self.assertIn(f"error: test `{name}` was ended by an access violation or a stack overflow\n", tested.err)
        for name in ("aborts", "thrown", "asserts"):
            self.assertIn(f"error: test `{name}` was ended by {aborted}\n", tested.err, msg=repr(tested))
        self.assertNotIn("`one` was ended", tested.err)

    def test_a_test_that_does_not_find_a_dll_fails_and_opens_no_window(self):
        """libheif and zenoh-pico: their tests are in another folder than their DLL. The window that
        Windows opened for it stood until CTest's limit, 25 minutes for each test."""
        proj = self.make_project("no-dll", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(p C)\nenable_testing()\n"
                              "add_library(l SHARED l.c)\n"
                              "set_target_properties(l PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/elsewhere)\n"
                              "add_executable(t t.c)\ntarget_link_libraries(t l)\nadd_test(NAME t COMMAND t)\n"
                              "set_tests_properties(t PROPERTIES TIMEOUT 60)\n",
            "l.c": "__declspec(dllexport) int l(void) { return 0; }\n",
            "t.c": "int l(void);\nint main(void) { return l(); }\n"})
        self.assertOk(self.mud("build", cwd=proj))
        tested = self.mud("test", cwd=proj, timeout=300)
        self.assertExit(tested, 1)
        self.assertIn("0xc0000135", tested.out.lower(), msg=repr(tested))
        self.assertNotIn("Timeout", tested.out, msg=repr(tested))

    def test_a_path_that_is_too_long_is_the_reason_given(self):
        deep = self.tmp
        while len(str(deep)) < 235:
            deep /= "a" * min(40, 236 - len(str(deep)))
        deep.mkdir(parents=True)
        (deep / "mud.toml").write_text('[package]\nname = "deep"\nversion = "0.1.0"\n', encoding="utf-8")
        (deep / "src").mkdir()
        (deep / "src" / "main.cpp").write_text("int main() {}\n", encoding="utf-8")
        res = self.mud("build", cwd=deep)
        if res.code != 0:  # where Windows is told to allow long paths, CMake or the compiler may cope
            self.assertRegex(res.err, r"  help: the (folder's )?path has \d+ characters", msg=repr(res))


if __name__ == "__main__":
    unittest.main()
