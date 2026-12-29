"""End-to-end tests for `mud run`."""

from pathlib import Path

from mudtest import MudTestCase


class RunTest(MudTestCase):
    def test_run_stdout_contains_only_program_output(self):
        proj = self.project("exe-only")

        # Cold run (includes configure + build + execute): stdout must carry only the program.
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
        self.assertStatusLine(res, "Running")

    def test_run_passes_arguments_after_double_dash(self):
        proj = self.project("run-behavior")

        res = self.mud(
            "run",
            "--",
            "--args",
            "alpha",
            "two words",
            "--release",
            "-v",
            "--bin",
            "ignored",
            cwd=proj,
        )
        self.assertOk(res)
        self.assertEqual(
            res.out,
            "arg:alpha\narg:two words\narg:--release\narg:-v\narg:--bin\narg:ignored\n",
            msg=repr(res),
        )

    def test_run_passes_stdin_and_stderr_through(self):
        proj = self.project("run-behavior")

        res = self.mud(
            "run",
            "--",
            "--stdin",
            "--stderr",
            cwd=proj,
            stdin="first line\nsecond line\n",
        )
        self.assertOk(res)
        self.assertEqual(res.out, "stdin:first line\nstdin:second line\n", msg=repr(res))
        self.assertIn("PROGRAM_STDERR_MARKER", res.err, msg=repr(res))

    def test_a_program_that_crashes_is_said_to_and_one_that_ends_with_a_code_is_not(self):
        proj = self.make_project("falls", {
            "mud.toml": '[package]\nname = "falls"\nversion = "0.1.0"\n',
            "src/main.cpp": "#include <cstdlib>\n"
                            "int main(int argc, char** argv) {\n"
                            "  if (argc > 1) return std::atoi(argv[1]);\n"
                            "  int* volatile nowhere = nullptr;\n"
                            "  *nowhere = 1;\n"
                            "}\n"})
        fallen = self.mud("run", cwd=proj)
        self.assertNotEqual(fallen.code, 0, msg=repr(fallen))
        self.assertRegex(fallen.err, r"warning: `falls(\.exe)?` crashed: \w+", msg=repr(fallen))
        ended = self.mud("run", "--", "139", cwd=proj)
        self.assertExit(ended, 139)
        self.assertNotIn("crashed", ended.err, msg=repr(ended))

    def test_run_returns_program_exit_code(self):
        proj = self.project("run-behavior")

        for code in (0, 7, 42):
            with self.subTest(exit_code=code):
                res = self.mud("run", "--", "--exit", str(code), cwd=proj)
                self.assertExit(res, code)

    def test_run_preserves_cwd_when_invoked_from_subdirectory(self):
        proj = self.project("run-behavior")
        subdir = proj / "sub" / "nested"
        subdir.mkdir(parents=True)

        res = self.mud("run", "--", "--cwd", cwd=subdir)
        self.assertOk(res)
        reported = Path(res.out.strip()).resolve()
        self.assertEqual(reported, subdir.resolve(), msg=repr(res))

    def test_run_multi_bin_selects_requested_executable(self):
        proj = self.project("multi-bin")

        res_a = self.mud("run", "--bin", "alpha", "--", "one", cwd=proj)
        self.assertOk(res_a)
        self.assertEqual(res_a.out, "bin=alpha one\n", msg=repr(res_a))

        res_b = self.mud("run", "--bin", "beta", "--", "two", cwd=proj)
        self.assertOk(res_b)
        self.assertEqual(res_b.out, "bin=beta two\n", msg=repr(res_b))

    def test_run_multi_bin_without_flag_lists_executables_in_help(self):
        proj = self.project("multi-bin")

        res = self.mud("run", cwd=proj)
        self.assertFailed(res)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("alpha", help_line, msg=repr(res))
        self.assertIn("beta", help_line, msg=repr(res))

    def test_run_unknown_bin_fails(self):
        proj = self.project("multi-bin")

        res = self.mud("run", "--bin", "no_such_bin", cwd=proj)
        self.assertFailed(res)
        self.assertErrorFormat(res)

    def test_run_with_no_executables_fails(self):
        proj = self.project("lib-only")

        res = self.mud("run", cwd=proj)
        self.assertFailed(res)
        self.assertErrorFormat(res)
