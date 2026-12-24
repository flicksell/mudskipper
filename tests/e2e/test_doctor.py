"""End-to-end tests for `mud doctor` (cli.md, `mud doctor`)."""

import shutil
import sys

from mudtest import MudTestCase


class DoctorTest(MudTestCase):
    def test_every_check_is_one_line_on_stdout(self):
        res = self.mud("doctor")
        self.assertOk(res)
        self.assertEqual(res.err, "")
        lines = res.out.splitlines()
        checks = [line[6:].split(" ")[0] for line in lines]
        for check in ("compiler", "cmake", "ninja", "git", "home", "index", "network"):
            self.assertIn(check, checks, msg=repr(res))
        for line in lines:
            self.assertIn(line[:6], ("ok    ", "warn  "), msg=repr(res))
        self.assertNoAnsi(res)

    def test_a_compiler_command_is_a_warning(self):
        # What an open build does with `CC="ccache cc"`: it takes it (toolchain.md).
        env = self.env()
        env["CC"] = '"%s" -DX' % (shutil.which(env.get("CC") or "cc") or shutil.which("cl"))
        res = self.mud("doctor", env=env)
        self.assertOk(res)
        [line] = [line for line in res.out.splitlines() if line[6:].startswith("compiler")]
        self.assertTrue(line.startswith("warn"), msg=repr(res))
        self.assertIn("set CC and CXX to the compiler alone", line)

    def test_a_broken_override_fails_with_exit_1(self):
        env = self.env()
        env["MUD_NINJA"] = str(self.tmp / "missing-ninja")
        res = self.mud("doctor", env=env)
        self.assertExit(res, 1)
        self.assertIn("fail  ninja     MUD_NINJA is set to", res.out)
        self.assertErrorFormat(res)

    def test_an_override_that_is_another_program_fails(self):
        env = self.env()
        env["MUD_CMAKE"] = env["MUD_NINJA"] = sys.executable
        res = self.mud("doctor", env=env)
        self.assertExit(res, 1)
        for name, tool in (("cmake", "CMake"), ("ninja", "Ninja")):
            self.assertRegex(
                res.out, rf"(?m)^fail  {name}     .*, which does not answer `--version` like {tool};"
            )
