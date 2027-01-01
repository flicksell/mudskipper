"""End-to-end tests for CLI commands, flags, output format, and environment overrides."""

import shutil

from mudtest import MudTestCase


class CliTest(MudTestCase):
    def test_help_command(self):
        res = self.mud("help")
        self.assertOk(res)
        combined = res.out + res.err
        for cmd in ("new", "init", "build", "run", "test", "clean"):
            self.assertIn(cmd, combined, msg=repr(res))

    def test_help_flag(self):
        res = self.mud("--help")
        self.assertOk(res)
        combined = res.out + res.err
        for cmd in ("new", "init", "build", "run", "test", "clean"):
            self.assertIn(cmd, combined, msg=repr(res))

    def test_help_subcommands(self):
        for cmd in ("new", "init", "build", "run", "test", "clean"):
            with self.subTest(command=cmd):
                res = self.mud("help", cmd)
                self.assertOk(res)
                self.assertIn(cmd, res.out + res.err, msg=repr(res))

    def test_unknown_command_exits_2(self):
        res = self.mud("frobnicate")
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("frobnicate", res.err, msg=repr(res))
        self.assertIn("did you mean `status`? ", self.mud("list").err)
        self.assertIn("to add a library to the project, run `mud add fmt`", self.mud("install", "fmt").err)

    def test_unknown_flag_exits_2(self):
        proj = self.project("exe-only")
        res = self.mud("build", "--not-a-real-flag", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)

    def test_missing_required_arguments_exit_2(self):
        proj = self.project("exe-only")
        cases = [
            ("new",),
            ("run", "--bin"),
            ("-C",),
            ("build", "-j"),
        ]
        for args in cases:
            with self.subTest(args=args):
                res = self.mud(*args, cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)

    def test_flag_on_inapplicable_command_exits_2(self):
        proj = self.project("exe-only")
        res = self.mud("clean", "--release", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)

    def test_invalid_jobs_value_exits_2(self):
        proj = self.project("exe-only")
        res = self.mud("build", "-j", "notanumber", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)

    def test_missing_manifest_fails(self):
        empty = self.tmp / "empty"
        empty.mkdir()
        res = self.mud("build", cwd=empty)
        self.assertFailed(res)
        self.assertErrorFormat(res)

    def test_dash_c_flag(self):
        proj = self.project("app-lib-test")
        elsewhere = self.tmp / "elsewhere"
        elsewhere.mkdir()

        res = self.mud("-C", proj, "build", cwd=elsewhere)
        self.assertOk(res)

        res = self.mud("-C", proj, "run", cwd=elsewhere)
        self.assertOk(res)
        self.assertIn("Hello from game!", res.out, msg=repr(res))

        res = self.mud("-C", proj, "test", cwd=elsewhere)
        self.assertOk(res)

        res = self.mud("-C", proj, "clean", cwd=elsewhere)
        self.assertOk(res)
        self.assertEqual(sorted(p.name for p in (proj / ".mud").iterdir()), [".gitignore", "lock"])
        self.assertFalse((proj / "compile_commands.json").exists())

    def test_dash_c_nonexistent_dir_fails(self):
        missing = self.tmp / "does-not-exist"
        res = self.mud("-C", missing, "build", cwd=self.tmp)
        self.assertFailed(res)
        self.assertErrorFormat(res)

    def test_quiet_flag(self):
        proj = self.project("exe-only")

        res = self.mud("build", "-q", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "", msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

        res = self.mud("run", "--quiet", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "hello from exe-only\n", msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

        res = self.mud("clean", "-q", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "", msg=repr(res))
        self.assertEqual(res.err, "", msg=repr(res))

    def test_quiet_still_prints_errors(self):
        proj = self.project("bad-unknown-key")
        res = self.mud("build", "-q", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("warning", res.err, msg=repr(res))

    def test_verbose_shows_configure_and_compiler_commands(self):
        normal_proj = self.project("exe-only")
        normal_res = self.mud("build", cwd=normal_proj)
        self.assertOk(normal_res)
        self.assertNotIn(
            "Configuring done",
            normal_res.out + normal_res.err,
            msg=f"configure output should be hidden without -v\n{normal_res!r}",
        )

        # Clean and rebuild with -v to inspect configure + compiler output.
        self.assertOk(self.mud("clean", cwd=normal_proj))
        verbose_res = self.mud("build", "-v", cwd=normal_proj)
        self.assertOk(verbose_res)
        combined = verbose_res.out + verbose_res.err
        self.assertIn("Configuring done", combined, msg=repr(verbose_res))
        self.assertIn("main.cpp", combined, msg=repr(verbose_res))

        self.assertOk(self.mud("clean", cwd=normal_proj))
        long_res = self.mud("build", "--verbose", cwd=normal_proj)
        self.assertOk(long_res)
        self.assertIn("Configuring done", long_res.out + long_res.err, msg=repr(long_res))

    def test_status_lines_and_no_ansi(self):
        proj = self.project("exe-only")

        first = self.mud("build", cwd=proj)
        self.assertOk(first)
        self.assertNoAnsi(first)
        self.assertStatusLine(first, "Configuring")
        self.assertStatusLine(first, "Building")
        self.assertStatusLine(first, "Finished")

        # Unchanged second build skips configure.
        second = self.mud("build", cwd=proj)
        self.assertOk(second)
        self.assertNoAnsi(second)
        self.assertNotIn(f"{'Configuring':>12} ", second.err, msg=repr(second))

    def test_jobs_flag(self):
        proj = self.project("app-lib-test")
        self.assertOk(self.mud("build", "-j", "1", cwd=proj))
        run_res = self.mud("run", "--jobs", "2", cwd=proj)
        self.assertOk(run_res)
        self.assertIn("Hello from game!", run_res.out, msg=repr(run_res))
        self.assertOk(self.mud("test", "-j", "1", cwd=proj))

    def test_mud_cmake_and_mud_ninja_overrides_respected(self):
        proj = self.project("exe-only")

        # Confirm the project builds cleanly with the default environment first.
        self.assertOk(self.mud("build", cwd=proj))
        self.assertOk(self.mud("clean", cwd=proj))

        env_bad_cmake = self.env()
        env_bad_cmake["MUD_CMAKE"] = str(self.tmp / "nonexistent-cmake")
        res = self.mud("build", cwd=proj, env=env_bad_cmake)
        self.assertFailed(res)
        self.assertErrorFormat(res)
        tools_dir = self.home / "tools"
        if tools_dir.exists():
            self.assertEqual(list(tools_dir.iterdir()), [], msg="must not download cmake")

        shutil.rmtree(proj / ".mud", ignore_errors=True)
        env_bad_ninja = self.env()
        env_bad_ninja["MUD_NINJA"] = str(self.tmp / "nonexistent-ninja")
        res = self.mud("build", cwd=proj, env=env_bad_ninja)
        self.assertFailed(res)
        self.assertErrorFormat(res)
        if tools_dir.exists():
            self.assertEqual(list(tools_dir.iterdir()), [], msg="must not download ninja")
