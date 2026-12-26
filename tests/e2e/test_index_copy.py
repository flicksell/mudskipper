"""The copy of the index in registry/ and the commit INDEX_REF names (tools/refresh-index.py)."""

import shutil
import subprocess
import sys
import unittest

from mudtest import REPO, MudTestCase


class IndexCopy(MudTestCase):
    def setUp(self):
        super().setUp()
        self.index, self.tool = self.tmp / "index", self.tmp / "tool"
        for repository in (self.index, self.tool):
            (repository / "registry").mkdir(parents=True)
            self.git(repository, "init", "-q", "-b", "main")
        (self.tool / "tools").mkdir()
        shutil.copy(REPO / "tools" / "refresh-index.py", self.tool / "tools")
        (self.index / "registry" / "a.toml").write_text("one\n")
        (self.tool / "registry" / "old.toml").write_text("old\n")
        self.first = self.commit(self.index)

    def git(self, folder, *args):
        return subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.org", *args], cwd=folder,
                              check=True, capture_output=True, text=True).stdout.strip()

    def commit(self, folder):
        self.git(folder, "add", "-A")
        self.git(folder, "commit", "-qm", "x")
        return self.git(folder, "rev-parse", "HEAD")

    def refresh(self, *args):
        return subprocess.run([sys.executable, "tools/refresh-index.py", "--from", str(self.index), *args],
                              cwd=self.tool, capture_output=True, text=True)

    def test_the_copy_is_a_commit_of_the_index_and_stays_it(self):
        self.assertEqual(self.refresh().returncode, 0)
        self.assertEqual([p.name for p in (self.tool / "registry").iterdir()], ["a.toml"])
        self.assertEqual((self.tool / "INDEX_REF").read_text(), self.first + "\n")
        self.commit(self.tool)
        self.assertEqual(self.refresh("--check").returncode, 0)

        # A newer index is no drift: the copy is of the commit it names.
        (self.index / "registry" / "b.toml").write_text("two\n")
        self.commit(self.index)
        self.assertEqual(self.refresh("--check").returncode, 0)

        (self.tool / "registry" / "a.toml").write_text("changed here\n")
        self.commit(self.tool)
        checked = self.refresh("--check")
        self.assertEqual(checked.returncode, 1)
        self.assertIn("registry/a.toml", checked.stdout)

    def test_a_commit_outside_main_is_refused(self):
        self.git(self.index, "checkout", "-q", "-b", "other")
        (self.index / "registry" / "a.toml").write_text("other\n")
        other = self.commit(self.index)
        self.assertNotEqual(self.refresh(other).returncode, 0)
        self.assertTrue((self.tool / "registry" / "old.toml").exists())


if __name__ == "__main__":
    unittest.main()
