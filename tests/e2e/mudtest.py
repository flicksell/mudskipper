"""Shared helpers for end-to-end tests. See docs/contracts/testing.md."""

import functools
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FIXTURES = REPO / "tests" / "fixtures"

# Set by run.py before tests are loaded.
MUD_BINARY = None


class Completed:
    def __init__(self, code, out, err):
        self.code = code
        self.out = out
        self.err = err

    def __repr__(self):
        return f"exit {self.code}\n--- stdout\n{self.out}\n--- stderr\n{self.err}"


def network(test):
    """Marks a test that needs the network. Skipped unless MUD_TEST_NETWORK=1."""

    @functools.wraps(test)
    def wrapper(*args, **kwargs):
        if os.environ.get("MUD_TEST_NETWORK") != "1":
            raise unittest.SkipTest("needs the network; set MUD_TEST_NETWORK=1")
        return test(*args, **kwargs)

    return wrapper


class MudTestCase(unittest.TestCase):
    """Each test gets its own temporary folder and its own MUD_HOME inside it."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="mudtest-")
        self.tmp = Path(self._tmp.name).resolve()
        self.home = self.tmp / "mud-home"
        self.home.mkdir()

    def tearDown(self):
        self._tmp.cleanup()

    def project(self, fixture):
        """Copies tests/fixtures/<fixture> into the temporary folder and returns the copy."""
        target = self.tmp / fixture
        shutil.copytree(FIXTURES / fixture, target)
        return target

    def env(self):
        env = dict(os.environ)
        env["MUD_HOME"] = str(self.home)
        env["NO_COLOR"] = "1"
        # Use the machine's own tools when present so that tests download nothing.
        for variable, tool in (("MUD_CMAKE", "cmake"), ("MUD_NINJA", "ninja")):
            if variable not in env:
                found = shutil.which(tool)
                if found:
                    env[variable] = found
        return env

    def mud(self, *args, cwd=None, env=None, stdin=None):
        """Runs the mud binary. Returns a Completed with code, out and err."""
        result = subprocess.run(
            [str(MUD_BINARY), *map(str, args)],
            cwd=str(cwd or self.tmp),
            env=env or self.env(),
            input=stdin,
            capture_output=True,
            text=True,
            timeout=600,
        )
        return Completed(result.returncode, result.stdout, result.stderr)

    def assertOk(self, completed):
        self.assertEqual(completed.code, 0, msg=repr(completed))
