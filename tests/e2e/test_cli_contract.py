"""End-to-end tests for the parts of docs/contracts/cli.md the other files leave out:
flag positions and spellings, exact exit codes, where output goes, and when mud configures."""

import os
import shutil
import sys
from pathlib import Path

if sys.platform == "win32":
    import _winapi

from mudtest import MudTestCase

MAIN = "int main() { return 0; }\n"


def manifest(name="demo", rest=""):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 20\n{rest}'


class FlagTest(MudTestCase):
    def test_global_flags_before_and_after_the_command(self):
        proj = self.project("exe-only")
        elsewhere = self.tmp / "elsewhere"
        elsewhere.mkdir()

        # -q, in either position, silences a cold build.
        for args in (("-q", "build"), ("build", "-q"), ("--quiet", "build"), ("build", "--quiet")):
            with self.subTest(args=args):
                self.assertOk(self.mud("clean", "-q", cwd=proj))
                res = self.mud(*args, cwd=proj)
                self.assertOk(res)
                self.assertEqual(res.out + res.err, "", msg=repr(res))

        # -v, in either position, shows CMake's configure output.
        for args in (("-v", "build"), ("build", "-v"), ("--verbose", "build")):
            with self.subTest(args=args):
                self.assertOk(self.mud("clean", cwd=proj))
                res = self.mud(*args, cwd=proj)
                self.assertOk(res)
                self.assertIn("Configuring done", res.err, msg=repr(res))

        # -C, in either position, and together with the others.
        for args in (
            ("-C", proj, "run"),
            ("run", "-C", proj),
            ("-q", "-C", proj, "run"),
            ("run", "-q", "-C", proj),
        ):
            with self.subTest(args=args):
                res = self.mud(*args, cwd=elsewhere)
                self.assertOk(res)
                self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
        self.assertEqual(list(elsewhere.iterdir()), [])

    def test_dash_c_runs_the_program_in_that_folder(self):
        proj = self.project("run-behavior")
        sub = proj / "sub"
        sub.mkdir()
        res = self.mud("-C", sub, "run", "--", "--cwd", cwd=self.tmp)
        self.assertOk(res)
        self.assertEqual(os.path.realpath(res.out.strip()), os.path.realpath(sub), msg=repr(res))

    def test_long_flags_take_their_value_after_a_space_or_an_equals_sign(self):
        proj = self.project("multi-bin")
        for args in (
            ("run", "--bin", "alpha", "--jobs", "2"),
            ("run", "--bin=alpha", "--jobs=2"),
            ("run", "--jobs=1", "--release", "--bin=alpha"),
        ):
            with self.subTest(args=args):
                res = self.mud(*args, "--", "x", cwd=proj)
                self.assertOk(res)
                self.assertEqual(res.out, "bin=alpha x\n", msg=repr(res))

        # After `--` the same words belong to the program.
        res = self.mud("run", "--bin=beta", "--", "--bin=alpha", "-j4", "--", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "bin=beta --bin=alpha -j4 --\n", msg=repr(res))

    def test_short_jobs_flag_takes_its_value_attached_or_apart(self):
        proj = self.project("app-lib-test")
        self.assertOk(self.mud("build", "-j4", cwd=proj))
        self.assertOk(self.mud("build", "-j", "4", cwd=proj))
        self.assertOk(self.mud("test", "-j1", cwd=proj))
        res = self.mud("run", "-j2", "--release", cwd=proj)
        self.assertOk(res)
        self.assertIn("Hello from game!", res.out, msg=repr(res))

    def test_jobs_must_be_one_or_more(self):
        proj = self.project("exe-only")
        for jobs in (("-j", "0"), ("-j0",), ("--jobs", "0"), ("--jobs=0",), ("-j", "-1"), ("-j1x",)):
            for command in ("build", "run", "test"):
                with self.subTest(command=command, jobs=jobs):
                    res = self.mud(command, *jobs, cwd=proj)
                    self.assertExit(res, 2)
                    self.assertErrorFormat(res)
        self.assertFalse((proj / ".mud").exists(), msg="a usage error must not start a build")

    def test_quiet_with_verbose_is_a_usage_error(self):
        proj = self.project("exe-only")
        for args in (("-q", "-v", "build"), ("build", "-v", "-q"), ("--quiet", "run", "--verbose")):
            with self.subTest(args=args):
                res = self.mud(*args, cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertEqual(res.out, "", msg=repr(res))
        self.assertFalse((proj / ".mud").exists())

    def test_command_flags_come_after_the_command(self):
        proj = self.project("exe-only")
        for args in (("--release", "build"), ("-j", "2", "build"), ("--bin", "exe_only", "run")):
            with self.subTest(args=args):
                res = self.mud(*args, cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)

    def test_help_and_version_details(self):
        res = self.mud()
        self.assertOk(res)
        self.assertIn("Usage", res.out, msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

        res = self.mud("help", "frobnicate")
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("frobnicate", res.err, msg=repr(res))

        # Help is what the user asked for: it goes to stdout.
        res = self.mud("help", "run")
        self.assertOk(res)
        self.assertIn("--bin", res.out, msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

        res = self.mud("--version")
        self.assertEqual(res.err, "", msg=repr(res))


class ExitCodeTest(MudTestCase):
    """cli.md, "Exit codes": everything the user fixes in the command or the project is 2."""

    def test_no_project_is_exit_2(self):
        empty = self.tmp / "empty"
        empty.mkdir()
        for command in ("build", "run", "test", "clean"):
            with self.subTest(command=command):
                res = self.mud(command, cwd=empty)
                self.assertExit(res, 2)
                self.assertErrorFormat(res, require_help=True)
                self.assertIn("mud.toml", res.err, msg=repr(res))

        res = self.mud("-C", self.tmp / "does-not-exist", "build")
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("does-not-exist", res.err, msg=repr(res))

    def test_clean_outside_a_project_deletes_nothing(self):
        unrelated = self.tmp / "unrelated"
        (unrelated / ".mud").mkdir(parents=True)
        (unrelated / ".mud" / "keep.txt").write_text("keep\n", encoding="utf-8")
        (unrelated / "compile_commands.json").write_text("[]\n", encoding="utf-8")

        res = self.mud("clean", cwd=unrelated)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertTrue((unrelated / ".mud" / "keep.txt").is_file())
        self.assertTrue((unrelated / "compile_commands.json").is_file())

    def test_clean_with_nothing_to_delete_succeeds(self):
        proj = self.project("exe-only")
        before = self.project_entries(proj, ignore_mud=False)
        for folder in (proj, proj / "src"):
            res = self.mud("clean", cwd=folder)
            self.assertOk(res)
            self.assertEqual(res.err.strip(), "Removing nothing: there are no build files here")
        self.assertEqual(self.project_entries(proj, ignore_mud=False), before)

    def test_run_selection_errors_are_exit_2_and_build_nothing(self):
        multi = self.project("multi-bin")
        res = self.mud("run", cwd=multi)
        self.assertExit(res, 2)
        res = self.mud("run", "--bin", "no_such_bin", cwd=multi)
        self.assertExit(res, 2)
        self.assertIn("no_such_bin", res.err, msg=repr(res))
        self.assertEqual(sorted(p.name for p in (multi / ".mud").iterdir()), [".gitignore", "lock"])

        lib = self.project("lib-only")
        res = self.mud("run", cwd=lib)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertEqual(sorted(p.name for p in (lib / ".mud").iterdir()), [".gitignore", "lock"])

    def test_unknown_test_name_is_exit_2_and_help_lists_the_tests(self):
        proj = self.project("failing-test")
        (proj / "tests" / "ok_one.cpp").write_text(MAIN, encoding="utf-8")

        for names in (("no_such_test",), ("ok_one", "no_such_test"), ("ok",), ("ok_one_more",)):
            with self.subTest(names=names):
                res = self.mud("test", *names, cwd=proj)
                self.assertExit(res, 2)
                _, help_line = self.assertErrorFormat(res, require_help=True)
                self.assertIn("ok_one", help_line, msg=repr(res))
                self.assertIn("fail", help_line, msg=repr(res))
                self.assertEqual(res.out, "", msg=repr(res))

        # A package with no tests has no test of any name.
        res = self.mud("test", "anything", cwd=self.project("exe-only"))
        self.assertExit(res, 2)
        self.assertErrorFormat(res)

    def test_test_names_are_matched_exactly(self):
        proj = self.make_project(
            "exact",
            {
                "mud.toml": manifest("exact"),
                "tests/ok.cpp": MAIN,
                "tests/v1.0.cpp": MAIN,
                # Each of these fails, and would run if names were prefixes or patterns.
                "tests/ok_not.cpp": "int main() { return 1; }\n",
                "tests/not_ok.cpp": "int main() { return 1; }\n",
                "tests/v1x0.cpp": "int main() { return 1; }\n",
            },
        )
        self.assertExit(self.mud("test", cwd=proj), 1)
        self.assertOk(self.mud("test", "ok", cwd=proj))
        self.assertOk(self.mud("test", "v1.0", cwd=proj))
        self.assertOk(self.mud("test", "v1.0", "ok", cwd=proj))
        self.assertExit(self.mud("test", "ok", "v1x0", cwd=proj), 1)

    def test_new_and_init_name_errors_are_exit_2(self):
        (self.tmp / "taken").mkdir()
        res = self.mud("new", "taken")
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertEqual(list((self.tmp / "taken").iterdir()), [])

        for name in ("Game", "9lives", "has space", "a/b", "dotted.name", "x" * 65):
            with self.subTest(name=name):
                res = self.mud("new", name)
                self.assertExit(res, 2)
                self.assertErrorFormat(res, require_help=True)
        self.assertFalse((self.tmp / "a").exists())
        self.assertEqual(sorted(p.name for p in self.tmp.iterdir()), ["mud-home", "taken"])

    def test_layout_problems_are_exit_2(self):
        cases = {
            "nothing-to-build": {"mud.toml": manifest()},
            "missing-main": {
                "mud.toml": manifest(rest='\n[[bin]]\nname = "app"\nmain = "src/gone.cpp"\n')
            },
            "duplicate-bins": {
                "mud.toml": manifest(
                    rest='\n[[bin]]\nname = "dup"\nmain = "a.cpp"\n\n[[bin]]\nname = "dup"\nmain = "b.cpp"\n'
                ),
                "a.cpp": MAIN,
                "b.cpp": MAIN,
            },
            "missing-script": {
                "mud.toml": manifest(rest='\n[cmake]\nscript = "gone.cmake"\n'),
                "src/main.cpp": MAIN,
            },
        }
        for label, files in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(label, files)
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertEqual(sorted(p.name for p in (proj / ".mud").iterdir()), [".gitignore", "lock"])

    def test_work_that_fails_is_exit_1(self):
        proj = self.make_project(
            "broken",
            {"mud.toml": manifest("broken"), "src/main.cpp": "int main() { return COMPILE_ERROR_MARKER; }\n"},
        )
        for command in ("build", "run", "test"):
            with self.subTest(command=command):
                res = self.mud(command, cwd=proj)
                self.assertExit(res, 1)
                self.assertErrorFormat(res)
                self.assertIn("COMPILE_ERROR_MARKER", res.err, msg=repr(res))
                self.assertEqual(res.out, "", msg=repr(res))

    def test_compiler_variables_empty_counts_as_unset_and_bad_is_exit_1(self):
        proj = self.project("exe-only")

        env = self.env()
        env["CC"] = ""
        env["CXX"] = ""
        self.assertOk(self.mud("build", cwd=proj, env=env))
        self.assertOk(self.mud("clean", cwd=proj))

        for variable in ("CC", "CXX"):
            with self.subTest(variable=variable):
                env = self.env()
                env[variable] = str(self.tmp / "no-such-compiler")
                res = self.mud("build", cwd=proj, env=env)
                self.assertExit(res, 1)
                self.assertErrorFormat(res)
                self.assertIn(variable, res.err, msg=repr(res))

        for variable in ("MUD_CMAKE", "MUD_NINJA"):
            with self.subTest(variable=variable):
                env = self.env()
                env[variable] = str(self.tmp / "no-such-tool")
                res = self.mud("build", cwd=proj, env=env)
                self.assertExit(res, 1)
                self.assertErrorFormat(res)
                self.assertIn(variable, res.err, msg=repr(res))


class NewInitDetailsTest(MudTestCase):
    def test_init_name_flag(self):
        odd = self.tmp / "My Project"
        odd.mkdir()

        # The folder's name is no package name: the help points at --name.
        res = self.mud("init", cwd=odd)
        self.assertExit(res, 2)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("--name", help_line, msg=repr(res))
        self.assertEqual(list(odd.iterdir()), [])

        res = self.mud("init", "--name", "Also Bad", cwd=odd)
        self.assertExit(res, 2)
        self.assertEqual(list(odd.iterdir()), [])

        res = self.mud("init", "--name", "custom", cwd=odd)
        self.assertOk(res)
        self.assertStatusLine(res, "Creating")
        self.assertIn('name = "custom"', (odd / "mud.toml").read_text(encoding="utf-8"))
        run = self.mud("run", cwd=odd)
        self.assertOk(run)
        self.assertEqual(run.out, "Hello from custom!\n", msg=repr(run))

        # --name=value, with --lib, in a folder whose own name would have done.
        lib = self.tmp / "plain"
        lib.mkdir()
        self.assertOk(self.mud("init", "--lib", "--name=other-name", cwd=lib))
        self.assertTrue((lib / "include" / "other-name" / "other-name.hpp").is_file())
        self.assertTrue((lib / "src" / "other-name.cpp").is_file())
        self.assertOk(self.mud("test", cwd=lib))

    def test_new_lib_with_a_dash_uses_an_underscore_namespace(self):
        self.assertOk(self.mud("new", "my-lib", "--lib"))
        proj = self.tmp / "my-lib"
        (proj / "tests" / "ns.cpp").write_text(
            '#include "my-lib/my-lib.hpp"\n'
            "int main() {\n"
            "  int (*fn)(int, int) = &my_lib::add;\n"
            "  return fn(40, 2) == 42 ? 0 : 1;\n"
            "}\n",
            encoding="utf-8",
        )
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("100% tests passed", res.out, msg=repr(res))

    def test_new_writes_nothing_but_the_starter_files(self):
        self.assertOk(self.mud("new", "app"))
        self.assertEqual(
            self.project_entries(self.tmp / "app", ignore_mud=False),
            {".gitignore", "AGENTS.md", "mud.toml", "src", "src/main.cpp"},
        )
        self.assertOk(self.mud("new", "lib", "--lib"))
        self.assertEqual(
            self.project_entries(self.tmp / "lib", ignore_mud=False),
            {
                ".gitignore",
                "AGENTS.md",
                "mud.toml",
                "include",
                "include/lib",
                "include/lib/lib.hpp",
                "src",
                "src/lib.cpp",
                "tests",
                "tests/lib.cpp",
            },
        )
        # The starter code is clean under the strictest settings mud offers.
        for name in ("app", "lib"):
            proj = self.tmp / name
            with open(proj / "mud.toml", "a", encoding="utf-8") as file:
                file.write('\n[build]\nwarnings = "all"\nwarnings-as-errors = true\n')
            self.assertOk(self.mud("test", cwd=proj))

    def test_lib_rejects_cpp_keyword_names_while_app_allows_them(self):
        for name in ("class", "new", "int", "namespace", "static-cast"):
            with self.subTest(new_lib=name):
                res = self.mud("new", name, "--lib")
                self.assertExit(res, 2)
                _, help_line = self.assertErrorFormat(res, require_help=True)
                self.assertIn("choose another name", help_line, msg=repr(res))
                self.assertFalse((self.tmp / name).exists())

        kw_dir = self.tmp / "init-kw" / "namespace"
        kw_dir.mkdir(parents=True)
        res = self.mud("init", "--lib", cwd=kw_dir)
        self.assertExit(res, 2)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("choose another name", help_line, msg=repr(res))
        self.assertIn("--name", help_line, msg=repr(res))
        self.assertEqual(list(kw_dir.iterdir()), [])

        res = self.mud("init", "--lib", "--name", "int", cwd=kw_dir)
        self.assertExit(res, 2)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("choose another name", help_line, msg=repr(res))
        self.assertEqual(list(kw_dir.iterdir()), [])

        # Without --lib, a keyword name still builds and runs cleanly.
        self.assertOk(self.mud("new", "class"))
        ran = self.mud("run", cwd=self.tmp / "class")
        self.assertOk(ran)
        self.assertEqual(ran.out, "Hello from class!\n", msg=repr(ran))

        self.assertOk(self.mud("init", cwd=kw_dir))
        ran_init = self.mud("run", cwd=kw_dir)
        self.assertOk(ran_init)
        self.assertEqual(ran_init.out, "Hello from namespace!\n", msg=repr(ran_init))


class OutputTest(MudTestCase):
    """cli.md, "Output": build tools write to stderr, never to stdout."""

    def test_build_tool_output_never_reaches_stdout(self):
        proj = self.project("app-lib-test")

        cold = self.mud("build", cwd=proj)
        self.assertOk(cold)
        self.assertEqual(cold.out, "", msg=repr(cold))
        # Ninja's progress is on stderr, between the status lines.
        self.assertIn("main.cpp", cold.err, msg=repr(cold))

        self.assertOk(self.mud("clean", cwd=proj))
        verbose = self.mud("build", "-v", cwd=proj)
        self.assertOk(verbose)
        self.assertEqual(verbose.out, "", msg=repr(verbose))
        self.assertIn("Configuring done", verbose.err, msg=repr(verbose))

        self.assertOk(self.mud("clean", cwd=proj))
        release = self.mud("build", "--release", "-j", "2", cwd=proj)
        self.assertOk(release)
        self.assertEqual(release.out, "", msg=repr(release))

        # A cold `mud test`: stdout has the test results and nothing of the build.
        self.assertOk(self.mud("clean", cwd=proj))
        tested = self.mud("test", cwd=proj)
        self.assertOk(tested)
        self.assertIn("100% tests passed", tested.out, msg=repr(tested))
        self.assertNotIn("Building", tested.out, msg=repr(tested))
        self.assertNotIn("Linking", tested.out, msg=repr(tested))
        self.assertNotIn(".cpp", tested.out, msg=repr(tested))
        self.assertStatusLine(tested, "Testing")

    def test_failed_configure_shows_cmake_output_on_stderr_and_exits_1(self):
        proj = self.project("exe-only")
        script = proj / "build.cmake"
        script.write_text('message(FATAL_ERROR "CONFIGURE_FAILURE_MARKER")\n', encoding="utf-8")

        for args in (("build",), ("build", "-q"), ("run",)):
            with self.subTest(args=args):
                res = self.mud(*args, cwd=proj)
                self.assertExit(res, 1)
                self.assertErrorFormat(res)
                self.assertIn("CONFIGURE_FAILURE_MARKER", res.err, msg=repr(res))
                self.assertEqual(res.out, "", msg=repr(res))

        # Once the script is repaired the project builds: the failure was not remembered.
        script.write_text("# nothing\n", encoding="utf-8")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))

    def test_quiet_shows_build_output_only_when_the_build_fails(self):
        proj = self.project("exe-only")
        res = self.mud("run", "-q", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

        (proj / "src" / "main.cpp").write_text("int main() { return QUIET_ERROR_MARKER; }\n", encoding="utf-8")
        res = self.mud("build", "-q", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res)
        self.assertEqual(res.out, "", msg=repr(res))
        self.assertIn("QUIET_ERROR_MARKER", res.err, msg=repr(res))
        self.assertNotIn(f"{'Building':>12} ", res.err, msg=repr(res))

    def test_quiet_test_prints_results_only_when_a_test_fails(self):
        passing = self.project("app-lib-test")
        res = self.mud("test", "-q", cwd=passing)
        self.assertOk(res)
        self.assertEqual(res.out + res.err, "", msg=repr(res))

        failing = self.project("failing-test")
        res = self.mud("test", "-q", cwd=failing)
        self.assertExit(res, 1)
        self.assertIn("EXPECTED_TEST_FAILURE_MARKER", res.out + res.err, msg=repr(res))

    def test_status_line_texts(self):
        proj = self.project("exe-only")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        lines = res.err.splitlines()
        self.assertIn(" Configuring exe_only v0.1.0 (dev)", lines, msg=repr(res))
        self.assertIn("    Building exe_only v0.1.0 (dev)", lines, msg=repr(res))
        self.assertIn("     Running .mud/build/dev/bin/exe_only", lines, msg=repr(res))
        self.assertTrue(any(line.startswith("    Finished dev in ") for line in lines), msg=repr(res))

        res = self.mud("test", "--release", cwd=proj)
        self.assertOk(res)
        lines = res.err.splitlines()
        self.assertIn(" Configuring exe_only v0.1.0 (release)", lines, msg=repr(res))
        self.assertIn("     Testing no tests", lines, msg=repr(res))
        self.assertTrue(any(line.startswith("    Finished release in ") for line in lines), msg=repr(res))

    def test_tests_run_in_the_project_root(self):
        proj = self.make_project(
            "test-cwd",
            {
                "mud.toml": manifest("test_cwd"),
                "data/input.txt": "42\n",
                "tests/reads.cpp": (
                    "#include <fstream>\n"
                    'int main() { int n = 0; std::ifstream("data/input.txt") >> n; return n == 42 ? 0 : 1; }\n'
                ),
            },
        )
        sub = proj / "tests"
        self.assertOk(self.mud("test", cwd=sub))
        self.assertOk(self.mud("-C", sub, "test", "reads", cwd=self.tmp))


class RegenerationTest(MudTestCase):
    """generated-cmake.md, "Regeneration": an unchanged project is not configured again."""

    CONFIGURING = f"{'Configuring':>12} "

    def stamps(self, proj, profile="dev"):
        watched = [
            proj / ".mud" / "gen" / "CMakeLists.txt",
            proj / ".mud" / "toolchain" / f"{profile}.cmake",
            proj / ".mud" / "build" / profile / "CMakeCache.txt",
            proj / ".mud" / "build" / profile / "build.ninja",
            proj / ".mud" / "build" / profile / "bin" / ("game.exe" if sys.platform == "win32" else "game"),
        ]
        return {path.name: path.stat().st_mtime_ns for path in watched}

    def test_second_build_does_not_regenerate_reconfigure_or_relink(self):
        proj = self.project("app-lib-test")
        first = self.mud("build", cwd=proj)
        self.assertOk(first)
        self.assertIn(self.CONFIGURING, first.err, msg=repr(first))
        before = self.stamps(proj)

        for command in (("build",), ("run",), ("test",), ("build", "-v")):
            with self.subTest(command=command):
                res = self.mud(*command, cwd=proj)
                self.assertOk(res)
                self.assertNotIn(self.CONFIGURING, res.err, msg=repr(res))
                self.assertNotIn("Configuring done", res.err, msg=repr(res))
                self.assertEqual(self.stamps(proj), before)

    def test_manifest_change_that_leaves_the_build_alone_does_not_reconfigure(self):
        proj = self.project("app-lib-test")
        self.assertOk(self.mud("build", cwd=proj))
        before = self.stamps(proj)

        with open(proj / "mud.toml", "a", encoding="utf-8") as file:
            file.write("# a comment changes the manifest, not the generated files\n")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertNotIn(self.CONFIGURING, res.err, msg=repr(res))
        self.assertEqual(self.stamps(proj), before)

    def test_switching_profiles_does_not_reconfigure(self):
        proj = self.project("app-lib-test")
        self.assertOk(self.mud("build", cwd=proj))
        release = self.mud("build", "--release", cwd=proj)
        self.assertOk(release)
        self.assertIn(self.CONFIGURING, release.err, msg=repr(release))
        dev_before = self.stamps(proj)
        release_before = self.stamps(proj, "release")

        for flags in ((), ("--release",), (), ("--release",)):
            res = self.mud("build", *flags, cwd=proj)
            self.assertOk(res)
            self.assertNotIn(self.CONFIGURING, res.err, msg=repr(res))
        self.assertEqual(self.stamps(proj), dev_before)
        self.assertEqual(self.stamps(proj, "release"), release_before)

        # A source file added while on one profile reaches the other.
        (proj / "src" / "audio.cpp").write_text(
            '#include "game/world.hpp"\n'
            "namespace {\n"
            'struct Audio { Audio() { game::register_system("audio"); } } audio;\n'
            "} // namespace\n",
            encoding="utf-8",
        )
        res = self.mud("run", "--release", cwd=proj)
        self.assertOk(res)
        self.assertIn("systems = 2", res.out, msg=repr(res))
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertIn("systems = 2", res.out, msg=repr(res))
        self.assertIn(self.CONFIGURING, res.err, msg=repr(res))

    def test_compile_commands_follows_the_profile_built_last(self):
        proj = self.project("exe-only")
        root_copy = proj / "compile_commands.json"

        self.assertOk(self.mud("build", cwd=proj))
        self.assertIn(".mud/build/dev", root_copy.read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", "--release", cwd=proj))
        self.assertIn(".mud/build/release", root_copy.read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=proj))
        self.assertIn(".mud/build/dev", root_copy.read_text(encoding="utf-8"))

    def test_new_include_folder_and_new_script_are_picked_up(self):
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))

        # include/ did not exist: the header is only found once it is an include directory.
        (proj / "include" / "extra").mkdir(parents=True)
        (proj / "include" / "extra" / "extra.hpp").write_text("#define EXTRA_VALUE 7\n", encoding="utf-8")
        (proj / "src" / "main.cpp").write_text(
            '#include <cstdio>\n#include "extra/extra.hpp"\n'
            "#ifndef FROM_SCRIPT\n#define FROM_SCRIPT 0\n#endif\n"
            'int main() { std::printf("extra=%d script=%d\\n", EXTRA_VALUE, FROM_SCRIPT); return 0; }\n',
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "extra=7 script=0\n", msg=repr(res))

        # build.cmake did not exist either.
        (proj / "build.cmake").write_text(
            "target_compile_definitions(bin_exe_only PRIVATE FROM_SCRIPT=1)\n", encoding="utf-8"
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "extra=7 script=1\n", msg=repr(res))

    def test_cmake_options_of_every_type_and_a_changed_value(self):
        files = {
            "mud.toml": manifest(
                "opts", '\n[cmake]\noptions = { APP_ON = true, APP_OFF = false, APP_LEVEL = 3, APP_LABEL = "two words" }\n'
            ),
            "build.cmake": (
                'if(NOT APP_ON OR APP_OFF OR NOT APP_LEVEL EQUAL 3 OR NOT APP_LABEL STREQUAL "two words")\n'
                '  message(FATAL_ERROR "OPTIONS_NOT_PASSED")\n'
                "endif()\n"
                "target_compile_definitions(bin_opts PRIVATE APP_LEVEL=${APP_LEVEL})\n"
            ),
            "src/main.cpp": '#include <cstdio>\nint main() { std::printf("level=%d\\n", APP_LEVEL); return 0; }\n',
        }
        proj = self.make_project("opts", files)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "level=3\n", msg=repr(res))

        # A new value reaches CMake with no manual step. The script no longer insists on 3.
        (proj / "build.cmake").write_text(
            "target_compile_definitions(bin_opts PRIVATE APP_LEVEL=${APP_LEVEL})\n", encoding="utf-8"
        )
        (proj / "mud.toml").write_text(
            manifest("opts", "\n[cmake]\noptions = { APP_LEVEL = 5 }\n"), encoding="utf-8"
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "level=5\n", msg=repr(res))

    def test_removed_cmake_option_stops_applying_in_both_profiles(self):
        build_cmake = (
            'option(APP_FLAG "enable flag" OFF)\n'
            'set(APP_MODE "default" CACHE STRING "")\n'
            "if(APP_FLAG)\n"
            "  target_compile_definitions(bin_opts PRIVATE APP_FLAG_VAL=1)\n"
            "else()\n"
            "  target_compile_definitions(bin_opts PRIVATE APP_FLAG_VAL=0)\n"
            "endif()\n"
            "if(APP_PLAIN)\n"
            "  target_compile_definitions(bin_opts PRIVATE APP_PLAIN_VAL=1)\n"
            "else()\n"
            "  target_compile_definitions(bin_opts PRIVATE APP_PLAIN_VAL=0)\n"
            "endif()\n"
            'target_compile_definitions(bin_opts PRIVATE APP_MODE_VAL="${APP_MODE}")\n'
        )
        main_cpp = (
            "#include <cstdio>\n"
            "int main() {\n"
            '  std::printf("flag=%d plain=%d mode=%s\\n", APP_FLAG_VAL, APP_PLAIN_VAL, APP_MODE_VAL);\n'
            "  return 0;\n"
            "}\n"
        )
        proj = self.make_project(
            "rm-opt",
            {
                "mud.toml": manifest(
                    "opts",
                    '\n[cmake]\noptions = { APP_FLAG = true, APP_PLAIN = true, APP_MODE = "custom" }\n',
                ),
                "build.cmake": build_cmake,
                "src/main.cpp": main_cpp,
            },
        )
        for flags in ((), ("--release",)):
            res = self.mud("run", *flags, cwd=proj)
            self.assertOk(res)
            self.assertEqual(res.out, "flag=1 plain=1 mode=custom\n", msg=repr(res))

        # Remove all three options from mud.toml.
        (proj / "mud.toml").write_text(manifest("opts"), encoding="utf-8")

        for flags in ((), ("--release",)):
            with self.subTest(flags=flags):
                built = self.mud("build", "-v", *flags, cwd=proj)
                self.assertOk(built)
                self.assertIn("Configuring done", built.err, msg=repr(built))
                self.assertNotIn("The CXX compiler identification", built.err, msg=repr(built))

                ran = self.mud("run", *flags, cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out, "flag=0 plain=0 mode=default\n", msg=repr(ran))

        # No spurious reconfigure afterwards.
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn(self.CONFIGURING, again.err, msg=repr(again))

    def test_changed_cxx_takes_effect_on_a_project_already_built(self):
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))

        if sys.platform == "win32":
            self._changed_cxx_on_windows(proj)
            return

        # The same compiler behind another path, which notes every time it is used.
        real = shutil.which(os.environ.get("CXX") or "c++")
        self.assertTrue(real, msg="no C++ compiler on PATH")
        log = self.tmp / "compiler.log"
        wrapper = self.tmp / "wrapped" / "c++"
        wrapper.parent.mkdir()
        wrapper.write_text(f'#!/bin/sh\necho "$@" >> "{log}"\nexec "{real}" "$@"\n', encoding="utf-8")
        wrapper.chmod(0o755)

        env = self.env()
        env["CXX"] = str(wrapper)
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
        self.assertIn(self.CONFIGURING, res.err, msg=repr(res))
        self.assertIn("main.cpp", log.read_text(encoding="utf-8"), msg="the program was not rebuilt with CXX")

        # With the same CXX again there is nothing to do.
        log.unlink()
        res = self.mud("build", cwd=proj, env=env)
        self.assertOk(res)
        self.assertNotIn(self.CONFIGURING, res.err, msg=repr(res))
        self.assertFalse(log.exists(), msg=repr(res))

    def _changed_cxx_on_windows(self, proj):
        # The same compiler behind another path: its folder seen through a directory junction,
        # since cl.exe needs the files next to it.
        real = shutil.which(os.environ.get("CXX") or "cl")
        self.assertTrue(real, msg="no C++ compiler on PATH")
        wrapped = self.tmp / "wrapped"
        _winapi.CreateJunction(str(Path(real).parent), str(wrapped))
        try:
            env = self.env()
            env["CXX"] = str(wrapped / Path(real).name)
            res = self.mud("run", cwd=proj, env=env)
            self.assertOk(res)
            self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
            self.assertIn(self.CONFIGURING, res.err, msg=repr(res))
            commands = (proj / "compile_commands.json").read_text(encoding="utf-8")
            self.assertIn("wrapped", commands, msg="the program was not rebuilt with CXX")

            # With the same CXX again there is nothing to do.
            res = self.mud("build", cwd=proj, env=env)
            self.assertOk(res)
            self.assertNotIn(self.CONFIGURING, res.err, msg=repr(res))
        finally:
            os.rmdir(wrapped)

    def test_moved_project_folder_reconfigures_and_builds_automatically(self):
        proj = self.project("app-lib-test")
        for flags in (("--release",), ()):
            self.assertOk(self.mud("test", *flags, cwd=proj))

        moved = self.tmp / "renamed-project"
        shutil.move(str(proj), str(moved))

        dev_build = self.mud("build", cwd=moved)
        self.assertOk(dev_build)
        self.assertIn(self.CONFIGURING, dev_build.err, msg=repr(dev_build))
        cc = (moved / "compile_commands.json").read_text(encoding="utf-8")
        self.assertIn("renamed-project", cc)
        self.assertNotIn("app-lib-test", cc)

        dev_run = self.mud("run", cwd=moved)
        self.assertOk(dev_run)
        self.assertIn("Hello from game!", dev_run.out, msg=repr(dev_run))
        self.assertNotIn(self.CONFIGURING, dev_run.err, msg=repr(dev_run))
        self.assertOk(self.mud("test", cwd=moved))

        rel_build = self.mud("build", "--release", cwd=moved)
        self.assertOk(rel_build)
        self.assertIn(self.CONFIGURING, rel_build.err, msg=repr(rel_build))
        rel_run = self.mud("run", "--release", cwd=moved)
        self.assertOk(rel_run)
        self.assertIn("Hello from game!", rel_run.out, msg=repr(rel_run))
        self.assertOk(self.mud("test", "--release", cwd=moved))

        # Moving again and dropping state.json still recovers from the stale CMakeCache.txt.
        moved_again = self.tmp / "renamed-again"
        shutil.move(str(moved), str(moved_again))
        (moved_again / ".mud" / "state.json").unlink()
        again = self.mud("run", cwd=moved_again)
        self.assertOk(again)
        self.assertIn("Hello from game!", again.out, msg=repr(again))
        self.assertIn(self.CONFIGURING, again.err, msg=repr(again))

    def test_header_only_library_alone_builds_and_compiles_nothing(self):
        proj = self.make_project(
            "headers",
            {"mud.toml": manifest("headers"), "include/headers/h.hpp": "#pragma once\n"},
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("     Testing no tests", res.err.splitlines(), msg=repr(res))
        res = self.mud("run", cwd=proj)
        self.assertExit(res, 2)
        self.assertOk(self.mud("clean", cwd=proj))
        self.assertEqual(
            self.project_entries(proj, ignore_mud=False),
            {"mud.toml", ".mud", ".mud/.gitignore", ".mud/lock", "include", "include/headers", "include/headers/h.hpp"},
        )
