"""End-to-end tests for `mud doctor` (cli.md, `mud doctor`)."""

import shutil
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

    def test_a_home_that_cannot_be_made_fails(self):
        # As in a container that runs as a user without a home of its own. Below a file, since
        # permissions do not stop root.
        (self.tmp / "file").write_text("")
        env = self.env()
        env["MUD_HOME"] = str(self.tmp / "file" / "home")
        res = self.mud("doctor", env=env)
        self.assertExit(res, 1)
        self.assertRegex(res.out, r"(?m)^fail  home .*cannot be made; fix: .*MUD_HOME to a folder that is$")

        project = self.make_project("app", {"mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n',
                                            "src/main.cpp": "int main() { return 0; }\n"})
        res = self.mud("build", cwd=project, env=env)
        self.assertExit(res, 1)
        self.assertIn("MUD_HOME", self.assertErrorFormat(res, require_help=True)[1])

    def test_an_override_that_is_another_program_fails(self):
        env = self.env()
        env["MUD_CMAKE"] = env["MUD_NINJA"] = sys.executable
        res = self.mud("doctor", env=env)
        self.assertExit(res, 1)
        for name, tool in (("cmake", "CMake"), ("ninja", "Ninja")):
            self.assertRegex(
                res.out, rf"(?m)^fail  {name}     .*, which does not answer `--version` like {tool};"
            )

    @unittest.skipUnless(sys.platform == "darwin", "Xcode is macOS's")
    def test_developer_tools_that_are_gone_are_not_ok(self):
        # What is left selected when Xcode is deleted: `xcode-select -p` still prints it, and
        # /usr/bin/git, which runs the git of the selected tools, fails.
        gone = str(self.tmp / "Xcode.app/Contents/Developer")
        env = self.env()
        env.pop("CC", None), env.pop("CXX", None)
        env["DEVELOPER_DIR"] = gone
        env["PATH"] = "/usr/bin:/bin"
        res = self.mud("doctor", env=env)
        self.assertExit(res, 1)
        fix = f"; fix: DEVELOPER_DIR is set to {gone}: unset it, or set it to an installed Xcode"
        for check in (
            f"fail  compiler  no C++ compiler found: missing DEVELOPER_DIR path: {gone}",
            f"fail  xcode     {gone} is selected and does not exist",
            "warn  git       /usr/bin/git does not run: needed for libraries with a git source",
        ):
            self.assertIn(check + fix, res.out)
