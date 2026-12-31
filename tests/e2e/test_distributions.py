"""What tests/distributions/run.py proves in containers is what the documents say: it reads the
install commands from docs/platforms.md, so the other pages that give them have the same ones."""

import re
import unittest

from mudtest import REPO


def commands(page):
    """The Linux rows of a page's tables of install commands: the system, and its commands."""
    rows = {}
    for line in (REPO / "docs" / page).read_text(encoding="utf-8").splitlines():
        row = re.fullmatch(r"\| ([^|]+) \| `((?:sudo|apk|nix-shell) [^`|]+)` \|", line)
        if row:
            rows.setdefault(row[1], []).append(row[2])
    return rows


class Distributions(unittest.TestCase):
    def test_the_first_page_gives_the_commands_that_are_tested(self):
        tested, first = commands("platforms.md"), commands("getting-started.md")
        self.assertGreaterEqual(len(first), 5)
        for system, given in first.items():
            self.assertEqual(given[0], tested.get(system, [""])[0], msg=system)

    def test_every_system_with_a_command_is_in_the_workflow(self):
        script = (REPO / "tests" / "distributions" / "run.py").read_text(encoding="utf-8")
        for system in commands("platforms.md"):
            name = re.split(r"[ ,]", system)[0]
            self.assertIn(f'"{name}"', script)

    def test_a_release_is_tested_on_alpine_with_the_documented_packages(self):
        given = commands("platforms.md")["Alpine"][0].removeprefix("apk add ")
        text = (REPO / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
        self.assertIn(f"prepare: apk add --no-cache {given} > /dev/null\n", text)


if __name__ == "__main__":
    unittest.main()
