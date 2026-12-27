"""What mud shows in a console window of Windows, and folders whose names are not ASCII: a new
console has a code page that is not UTF-8, in which the compiler writes the paths of headers."""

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

    def test_a_program_of_the_user_has_the_code_page_that_the_console_had(self):
        proj = self.app(**{"src/main.cpp": "#include <cstdio>\n#include <windows.h>\n"
                                           'int main() { std::printf("page=%u\\n", GetConsoleOutputCP()); }\n'})
        shown = self.show("chcp 850 >nul & mud run", proj)
        self.assertIn("page=850", shown.text, msg=repr(shown))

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
        self.assertLess(time.monotonic() - start, 25, msg=repr(shown))
        self.assertNotEqual(shown.code, 0, msg=repr(shown))
        self.assertNotIn("error:", shown.text, msg=repr(shown))
        cmake = proj / "CMakeLists.txt"
        cmake.write_text(re.sub("sleep 30", "sleep 0", cmake.read_text(encoding="utf-8")), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))


if __name__ == "__main__":
    unittest.main()
