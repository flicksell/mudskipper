"""End-to-end tests for what a new user meets first: builds that say no more than what happened,
errors that say what to do, and mud interrupted half-way."""

import os
import signal
import subprocess
import time
import unittest

import mudtest
from mudtest import MudTestCase


class FirstRunTest(MudTestCase):
    def test_a_build_with_nothing_to_do_says_only_that_it_finished(self):
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))
        for command in (("build",), ("run",), ("test",)):
            res = self.mud(*command, cwd=proj)
            self.assertOk(res)
            lines = [line.split()[0] for line in res.err.splitlines()]
            self.assertEqual(lines[0], "Finished", msg=repr(res))
            self.assertRegex(res.err, r"\A +Finished dev in [0-9.]+s, isolated\n", msg=repr(res))
            for word in ("ninja:", "Building", "Configuring", "Using"):
                self.assertNotIn(word, res.err, msg=repr(res))

    def test_what_comes_from_this_machine_is_said_once_for_each_configure(self):
        cmake = "cmake_minimum_required(VERSION 3.20)\nproject(opened C)\nadd_executable(opened main.c)\n"
        proj = self.make_project("opened", {"CMakeLists.txt": cmake, "main.c": "int main(void) { return 0; }\n"})
        first = self.mud("build", cwd=proj)
        self.assertOk(first)
        self.assertIn("Using no library from this machine: to keep it so, run `mud init --isolated`\n", first.err, msg=repr(first))
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Using", again.err, msg=repr(again))
        for res in (first, again):
            self.assertRegex(res.err, r"(?m)^ +Finished dev in [0-9.]+s, no library from this machine$", msg=repr(res))
        # A configure that Ninja runs is one too.
        time.sleep(1.1)
        (proj / "CMakeLists.txt").write_text(cmake + "# changed\n", encoding="utf-8")
        changed = self.mud("build", cwd=proj)
        self.assertOk(changed)
        self.assertIn("Using no library from this machine: to keep it so, run `mud init --isolated`\n", changed.err, msg=repr(changed))

    def test_a_compile_error_is_shown_without_the_command(self):
        proj = self.project("exe-only")
        (proj / "src" / "main.cpp").write_text("int main() { return nope; }\n", encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res)
        self.assertRegex(res.err, r"(?m)^FAILED: src/main\.cpp\.o", msg=repr(res))
        self.assertIn("nope", res.err, msg=repr(res))
        self.assertNotIn("build stopped", res.err, msg=repr(res))
        self.assertNotIn("-DCMAKE", res.err, msg=repr(res))
        self.assertNotRegex(res.err, r"(?m) [-/]c ", msg=repr(res))
        verbose = self.mud("build", "-v", cwd=proj)
        self.assertExit(verbose, 1)
        self.assertRegex(verbose.err, r"(?m) [-/]c ", msg=repr(verbose))

    def test_a_header_of_a_library_of_the_index_is_told_how_to_get(self):
        proj = self.project("exe-only")
        (proj / "src" / "main.cpp").write_text("#include <fmt/format.h>\nint main() {}\n", encoding="utf-8")
        env = self.env()
        env.pop("MUD_REGISTRY", None)
        env["MUD_INDEX"] = "builtin"
        res = self.mud("build", cwd=proj, env=env)
        self.assertExit(res, 1)
        self.assertIn("  help: `fmt/format.h` belongs to `fmt`: mud add fmt\n", res.err, msg=repr(res))

    def test_a_link_without_the_library_of_a_header_says_which_to_add(self):
        """As after `mud remove zlib` where the system has a zlib.h too: only the link fails."""
        project = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n'
                        '[[bin]]\nname = "app"\nmain = "src/main.cpp"\ninclude = ["theirs"]\n',
            "theirs/zlib.h": 'extern "C" const char* zlibVersion(void);\n',
            "src/main.cpp": "#include <cstdio>\n#include <zlib.h>\nint main() { std::puts(zlibVersion()); }\n"})
        env = self.env()
        env.pop("MUD_REGISTRY", None)
        env["MUD_INDEX"] = "builtin"
        failed = self.mud("build", cwd=project, env=env)
        self.assertExit(failed, 1)
        self.assertIn("  help: `zlib.h`, which `src/main.cpp` includes, belongs to `zlib`, and the build does not "
                      "link that: mud add zlib\n", failed.err, msg=repr(failed))

    def test_a_test_without_a_main_is_told_where_one_is(self):
        url, rev = self.lib_repo("basic-leaf", tag="v1", branch="main")
        self.registry({"doctest": {"version": "2.5.3", "git": url, "tag": "v1", "rev": rev}})
        manifest = '[package]\nname = "checks"\nversion = "0.1.0"\n'
        proj = self.make_project("checks", {
            "mud.toml": manifest, "src/main.cpp": "int main() {}\n", "tests/adds.cpp": "int unused() { return 1; }\n",
        })
        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("  help: `test_adds` has no main(): every file directly in src/bin/ and in tests/ is a "
                      "program of its own", res.err, msg=repr(res))
        (proj / "mud.toml").write_text(manifest + '[dev-dependencies]\ndoctest = "*"\n', encoding="utf-8")
        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("`test_adds` has no main(): doctest writes one where DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN is "
                      "defined before its header is included\n", res.err, msg=repr(res))
        # Another symbol that is missing is not this.
        (proj / "tests" / "adds.cpp").write_text("int gone();\nint main() { return gone(); }\n", encoding="utf-8")
        self.assertNotIn("has no main()", self.mud("test", cwd=proj).err)

    def test_a_mistyped_name_is_told_the_one_it_is_near(self):
        proj = self.project("exe-only")
        for args, meant in (
            (("biuld",), "`build`"),
            (("build", "--relase"), "`--release`"),
            (("help", "manifst"), "`manifest`"),
        ):
            res = self.mud(*args, cwd=proj)
            self.assertExit(res, 2)
            self.assertErrorFormat(res)
            self.assertIn(f"did you mean {meant}?", res.err, msg=repr(res))
        res = self.mud("frobnicate", cwd=proj)
        self.assertNotIn("did you mean", res.err, msg=repr(res))

    def test_a_dependency_with_a_mistyped_name(self):
        proj = self.make_project("typo", {
            "mud.toml": '[package]\nname = "typo"\nversion = "0.1.0"\n[dependencies]\nfmtt = "*"\n',
            "src/main.cpp": "int main() {}\n",
        })
        env = self.env()
        env.pop("MUD_REGISTRY", None)
        env["MUD_INDEX"] = "builtin"
        res = self.mud("build", cwd=proj, env=env)
        self.assertExit(res, 2)
        self.assertIn("did you mean `fmt`?", res.err, msg=repr(res))
        self.assertIn('fmtt = { git = "<url>" }', res.err, msg=repr(res))

    def test_an_error_in_the_manifest_names_it_from_the_current_folder(self):
        proj = self.make_project("named", {
            "mud.toml": '[package]\nname = "named"\nversion = "0.1.0"\nnope = 1\n',
            "src/main.cpp": "int main() {}\n",
        })
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("error: mud.toml:4: ", res.err, msg=repr(res))
        res = self.mud("build", cwd=proj / "src")
        self.assertExit(res, 2)
        self.assertIn("named", res.err, msg=repr(res))
        self.assertNotIn("error: mud.toml:4: ", res.err, msg=repr(res))

    @unittest.skipIf(os.name == "nt", "a process group is not sent Ctrl-C on Windows")
    def test_an_interrupted_build_ends_by_the_signal_and_the_next_one_carries_on(self):
        proj = self.make_project("slow", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(slow NONE)\n"
                              "add_custom_command(OUTPUT slow.txt\n"
                              "  COMMAND ${CMAKE_COMMAND} -E touch started\n"
                              "  COMMAND ${CMAKE_COMMAND} -E sleep $ENV{MUD_TEST_NAP}\n"
                              '  COMMAND ${CMAKE_COMMAND} -E touch slow.txt)\n'
                              "add_custom_target(slow ALL DEPENDS slow.txt)\n",
        })
        env = dict(self.env(), MUD_TEST_NAP="30")
        build = subprocess.Popen([str(mudtest.MUD_BINARY), "build"], cwd=proj, env=env,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                                 start_new_session=True)
        started = proj / ".mud/build/dev/started"
        deadline = time.monotonic() + 60
        while not started.exists() and time.monotonic() < deadline and build.poll() is None:
            time.sleep(0.05)
        self.assertTrue(started.exists())
        os.killpg(build.pid, signal.SIGINT) # as the terminal sends it
        _, err = build.communicate(timeout=20)
        self.assertEqual(build.returncode, -signal.SIGINT, msg=err)
        self.assertNotIn("error: building", err)

        cmake = proj / "CMakeLists.txt"
        cmake.write_text(cmake.read_text(encoding="utf-8").replace("$ENV{MUD_TEST_NAP}", "0"), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
