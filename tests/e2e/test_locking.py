"""End-to-end tests for project locking in build, run, test and clean."""

import os
import subprocess
import sys
import threading

import mudtest
from mudtest import Completed, MudTestCase

if sys.platform == "win32":
    import msvcrt
else:
    import fcntl


# On Windows mud locks one byte far past the end of the file (src/util/filelock.cpp).
WINDOWS_LOCK_OFFSET = 0x7FFFFFFF


def lock(lock_file):
    """Takes the project lock as mud does: flock, or on Windows the byte mud locks."""
    if sys.platform == "win32":
        lock_file.seek(WINDOWS_LOCK_OFFSET)
        msvcrt.locking(lock_file.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        fcntl.flock(lock_file.fileno(), fcntl.LOCK_EX)


def unlock(lock_file):
    if sys.platform == "win32":
        lock_file.seek(WINDOWS_LOCK_OFFSET)
        msvcrt.locking(lock_file.fileno(), msvcrt.LK_UNLCK, 1)
    else:
        fcntl.flock(lock_file.fileno(), fcntl.LOCK_UN)


def manifest(name="lockdemo", rest=""):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 20\n{rest}'


class ProjectLockingTest(MudTestCase):
    def _start_and_wait_for_lock(self, cwd, *args, env=None, timeout=30.0):
        """Starts `mud` while the test holds `.mud/lock` and waits until `mud` prints
        its Waiting status line on stderr."""
        proc = subprocess.Popen(
            [str(mudtest.MUD_BINARY), *map(str, args)],
            cwd=str(cwd),
            env=env or self.env(),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        seen_err = []
        waiting = threading.Event()

        def read_until_waiting():
            for line in proc.stderr:
                seen_err.append(line)
                if "Waiting for another mud process" in line:
                    waiting.set()
                    return

        reader = threading.Thread(target=read_until_waiting, daemon=True)
        reader.start()
        reader.join(timeout)
        if waiting.is_set():
            return proc, "".join(seen_err)
        try:
            if reader.is_alive():
                raise AssertionError(
                    f"mud {' '.join(args)} did not report waiting within {timeout}s; "
                    f"stderr so far:\n{''.join(seen_err)}"
                )
            out = proc.stdout.read()
            code = proc.wait(timeout=10)
            raise AssertionError(
                f"mud {' '.join(args)} exited before waiting (exit {code})\n"
                f"--- stdout\n{out}\n--- stderr\n{''.join(seen_err)}"
            )
        except Exception:
            proc.kill()
            proc.wait()
            raise

    def _finish(self, proc, prefix_err, timeout=300):
        out, rest_err = proc.communicate(timeout=timeout)
        return Completed(proc.returncode, out, prefix_err + rest_err)

    def test_build_waits_for_lock_before_reading_manifest(self):
        leaf_url, leaf_rev = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "lock-build",
            {
                "mud.toml": manifest("lock_build"),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self.entries("basic-leaf"), [])

        lock_path = proj / ".mud" / "lock"
        with open(lock_path, "r+b") as lock_file:
            lock(lock_file)
            try:
                proc, waiting_err = self._start_and_wait_for_lock(proj, "build")
                # Update mud.toml while holding the lock, simulating a concurrent `mud add`.
                (proj / "mud.toml").write_text(
                    manifest(
                        "lock_build",
                        f'\n[dependencies]\nbasic-leaf = {{ git = "{leaf_url}", rev = "{leaf_rev}" }}\n',
                    ),
                    encoding="utf-8",
                )
            finally:
                unlock(lock_file)

        res = self._finish(proc, waiting_err)
        self.assertOk(res)
        self.assertStatusLine(res, "Waiting")
        self.assertTrue((proj / ".mud" / "gen" / "mud-deps.cmake").is_file(), msg=repr(res))
        self.assertEqual(len(self.entries("basic-leaf")), 1, msg=repr(res))

    def test_run_waits_for_lock_before_reading_manifest(self):
        proj = self.make_project(
            "lock-run",
            {
                "mud.toml": manifest("lock_run", '\n[build]\ndefines = ["STAGE=1"]\n'),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    'int main() { std::printf("stage=%d\\n", STAGE); return 0; }\n'
                ),
            },
        )
        first = self.mud("run", cwd=proj)
        self.assertOk(first)
        self.assertEqual(first.out, "stage=1\n", msg=repr(first))

        lock_path = proj / ".mud" / "lock"
        with open(lock_path, "r+b") as lock_file:
            lock(lock_file)
            try:
                proc, waiting_err = self._start_and_wait_for_lock(proj, "run")
                (proj / "mud.toml").write_text(
                    manifest("lock_run", '\n[build]\ndefines = ["STAGE=2"]\n'),
                    encoding="utf-8",
                )
            finally:
                unlock(lock_file)

        res = self._finish(proc, waiting_err)
        self.assertOk(res)
        self.assertStatusLine(res, "Waiting")
        self.assertEqual(res.out, "stage=2\n", msg=repr(res))

    def test_test_waits_for_lock_before_reading_manifest(self):
        proj = self.make_project(
            "lock-test",
            {
                "mud.toml": manifest("lock_test", '\n[build]\ndefines = ["EXPECTED=1"]\n'),
                "tests/check.cpp": "int main() { return EXPECTED == 2 ? 0 : 1; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))

        lock_path = proj / ".mud" / "lock"
        with open(lock_path, "r+b") as lock_file:
            lock(lock_file)
            try:
                proc, waiting_err = self._start_and_wait_for_lock(proj, "test")
                (proj / "mud.toml").write_text(
                    manifest("lock_test", '\n[build]\ndefines = ["EXPECTED=2"]\n'),
                    encoding="utf-8",
                )
            finally:
                unlock(lock_file)

        res = self._finish(proc, waiting_err)
        self.assertOk(res)
        self.assertStatusLine(res, "Waiting")

    def test_clean_waits_for_lock_and_keeps_lock_file(self):
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))
        lock_path = proj / ".mud" / "lock"
        before_stat = lock_path.stat()

        with open(lock_path, "r+b") as lock_file:
            lock(lock_file)
            try:
                proc, waiting_err = self._start_and_wait_for_lock(proj, "clean")
                # Nothing is deleted while the lock is held.
                self.assertTrue((proj / ".mud" / "state.json").is_file())
                self.assertTrue((proj / "compile_commands.json").is_file())
            finally:
                unlock(lock_file)

            res = self._finish(proc, waiting_err)
            self.assertOk(res)
            self.assertStatusLine(res, "Waiting")
            self.assertStatusLine(res, "Removing")
            self.assertNotIn("    Removing .mud\n", res.err, msg=repr(res))
            self.assertTrue((proj / ".mud").is_dir())
            self.assertEqual(sorted(p.name for p in (proj / ".mud").iterdir()), [".gitignore", "lock"])
            self.assertFalse((proj / "compile_commands.json").exists())

            # The lock file was never unlinked or replaced: same device and inode as our open fd.
            after_stat = lock_path.stat()
            fd_stat = os.fstat(lock_file.fileno())
            self.assertEqual((after_stat.st_dev, after_stat.st_ino), (before_stat.st_dev, before_stat.st_ino))
            self.assertEqual((after_stat.st_dev, after_stat.st_ino), (fd_stat.st_dev, fd_stat.st_ino))

        # A second clean finds nothing to delete and leaves the lock file untouched.
        again = self.mud("clean", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.err.strip(), "Removing nothing: there are no build files here", msg=repr(again))
        self.assertEqual((lock_path.stat().st_dev, lock_path.stat().st_ino), (before_stat.st_dev, before_stat.st_ino))

        # Building again works cleanly.
        self.assertOk(self.mud("build", cwd=proj))
        self.assertTrue((proj / "compile_commands.json").is_file())
