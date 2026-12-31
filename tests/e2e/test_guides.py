"""The pages of the documents that need no network, played as their readers play them: each command
does what the page says and prints what it shows (tests/guides/play.py; guides.yml plays the rest)."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import mudtest
from mudtest import REPO

PLAY = REPO / "tests" / "guides" / "play.py"


class Guides(unittest.TestCase):
    def play(self, *pages):
        with tempfile.TemporaryDirectory(prefix="guides-") as out:
            done = subprocess.run([sys.executable, str(PLAY), "--mud", str(mudtest.MUD_BINARY), "--out", str(Path(out)),
                                   "--offline", *pages], capture_output=True, encoding="utf-8", errors="replace")
        self.assertEqual(done.returncode, 0, msg=f"\n{done.stdout}\n{done.stderr}")

    @unittest.skipIf(sys.platform == "win32", "takes three minutes there: guides.yml plays it")
    def test_troubleshooting(self):
        self.play("docs/troubleshooting.md", "docs/troubleshooting-libraries.md", "docs/troubleshooting-cmake.md")

    def test_adding_libraries(self):
        self.play("docs/adding-libraries.md", "docs/recipes.md", "docs/library-authors.md")

    def test_build_cmake(self):
        self.play("docs/build-cmake.md", "docs/from-machine.md", "docs/ship.md")

    def test_workspaces(self):
        self.play("docs/workspaces.md")

    def test_the_examples_without_libraries(self):
        self.play("examples")

    def test_every_page_with_commands_is_played(self):
        sys.path.insert(0, str(PLAY.parent))
        import guide
        import pages
        shown = {path.relative_to(REPO).as_posix() for path in [REPO / "README.md", *(REPO / "docs").glob("*.md"), *(REPO / "examples").glob("*/README.md")]
                 if any(block.lang == "mud" for block in guide.code_blocks(path.read_text(encoding="utf-8")))}
        self.assertLessEqual(shown, set(pages.PAGES))


if __name__ == "__main__":
    unittest.main()
