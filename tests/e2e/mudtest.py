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

    def assertExit(self, completed, code):
        self.assertEqual(completed.code, code, msg=repr(completed))

    def assertFailed(self, completed):
        self.assertNotEqual(completed.code, 0, msg=repr(completed))

    def assertErrorFormat(self, completed, require_help=False):
        """Checks cli.md error format: 'error: <msg>' and optional '  help: <hint>' on stderr."""
        lines = completed.err.splitlines()
        error_lines = [line for line in lines if line.startswith("error: ")]
        self.assertTrue(
            error_lines,
            msg=f"expected 'error: <message>' on stderr\n{completed!r}",
        )
        message = error_lines[-1][len("error: "):]
        self.assertTrue(message, msg=f"empty error message\n{completed!r}")
        self.assertFalse(
            message[0].isupper(),
            msg=f"error message must start lower-case: {message!r}\n{completed!r}",
        )
        self.assertFalse(
            message.endswith("."),
            msg=f"error message must not end with a full stop: {message!r}\n{completed!r}",
        )
        help_lines = [line for line in lines if line.startswith("  help: ")]
        if require_help:
            self.assertTrue(
                help_lines,
                msg=f"expected '  help: <what to do>' on stderr\n{completed!r}",
            )
            self.assertTrue(
                help_lines[-1][len("  help: "):].strip(),
                msg=f"empty help line\n{completed!r}",
            )
        return error_lines[-1], (help_lines[-1] if help_lines else None)

    def assertStatusLine(self, completed, verb):
        """Checks cli.md status line format: verb right-aligned to 12 columns + space on stderr."""
        prefix = f"{verb:>12} "
        matched = any(line.startswith(prefix) for line in completed.err.splitlines())
        self.assertTrue(
            matched,
            msg=f"expected status line starting with {prefix!r} on stderr\n{completed!r}",
        )

    def assertNoAnsi(self, completed):
        self.assertNotIn("\x1b[", completed.out, msg=repr(completed))
        self.assertNotIn("\x1b[", completed.err, msg=repr(completed))

    def make_project(self, name, files):
        """Creates a project folder under self.tmp/<name> from a {relpath: content} mapping."""
        root = self.tmp / name
        root.mkdir(parents=True, exist_ok=True)
        for rel, content in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
        return root

    def project_entries(self, root, ignore_mud=True):
        """Returns relative POSIX paths of all files and directories under root."""
        root = Path(root)
        entries = set()
        for path in root.rglob("*"):
            rel = path.relative_to(root)
            if ignore_mud and rel.parts and rel.parts[0] == ".mud":
                continue
            entries.add(rel.as_posix())
        return entries
