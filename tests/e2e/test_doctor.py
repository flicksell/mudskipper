"""End-to-end tests for `mud doctor` (cli.md, `mud doctor`)."""

import sys
import unittest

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

    @unittest.skipIf(sys.platform == "win32", "the compiler there is found through Visual Studio")
    def test_a_compiler_with_arguments_is_a_warning(self):
        env = self.env()
        env.pop("CXX", None)
        env["CC"] = "cc -DZED=3"
        res = self.mud("doctor", env=env)
        self.assertOk(res)
        self.assertRegex(res.out, r"(?m)^warn  compiler  .*CC or CXX has arguments.*; fix: ")
