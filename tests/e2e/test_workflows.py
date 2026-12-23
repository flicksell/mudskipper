"""What every workflow in .github/workflows keeps to, since anyone can open a pull request on a
public repository: a token that can only read unless a job that no pull request starts says
otherwise, and no text from outside put into a script."""

import re
import unittest

from mudtest import REPO

GITHUB = REPO / ".github"
WORKFLOWS = sorted((GITHUB / "workflows").glob("*.yml"))
ACTIONS = sorted((GITHUB / "actions").glob("*/action.yml"))


def _scripts(text):
    """Each `run:` of a workflow with the number of its line: the text itself, or the block
    indented under it."""
    lines = text.splitlines()
    for number, line in enumerate(lines):
        match = re.match(r"^(\s*(?:- )?)run:\s*(.*)$", line)
        if not match:
            continue
        script = [match[2]]
        for below in lines[number + 1 :]:
            if below.strip() and len(below) - len(below.lstrip()) <= len(match[1]):
                break
            script.append(below)
        yield number + 1, "\n".join(script)


def _block(text, key):
    """The lines indented under the top-level `key:` of a workflow, or None without one."""
    match = re.search(rf"^{key}:[^\S\n]*(.*)\n((?:[ \t]+.*\n|\n|#.*\n)*)", text, re.M)
    return None if match is None else re.sub(r"^#.*$", "", match[1] + "\n" + match[2], flags=re.M)


class Workflows(unittest.TestCase):
    def test_there_are_workflows_to_check(self):
        self.assertIn("ci.yml", [path.name for path in WORKFLOWS])
        self.assertTrue(any(list(_scripts(path.read_text(encoding="utf-8"))) for path in WORKFLOWS))

    def test_the_token_only_reads(self):
        for path in WORKFLOWS:
            with self.subTest(path.name):
                given = _block(path.read_text(encoding="utf-8"), "permissions")
                self.assertIsNotNone(given, "no `permissions` at the top level")
                self.assertEqual(given.split(), ["contents:", "read"])

    def test_no_expression_is_put_into_a_script(self):
        # GitHub replaces it in the script's text before a shell reads it, so a branch name or an
        # input could be a command. Values go through `env`.
        for path in WORKFLOWS + ACTIONS:
            for line, script in _scripts(path.read_text(encoding="utf-8")):
                with self.subTest(f"{path.name}:{line}"):
                    self.assertNotIn("${{", script)

    def test_a_pull_request_reaches_no_secret_and_no_token_that_writes(self):
        started = 0
        for path in WORKFLOWS:
            text = path.read_text(encoding="utf-8")
            events = _block(text, "on")
            with self.subTest(path.name):
                # These run with the repository's own token and secrets for a fork's pull request.
                self.assertNotRegex(events, r"pull_request_target|workflow_run|issue_comment")
                if "pull_request" not in events:
                    continue
                started += 1
                self.assertNotIn("secrets.", text)
                self.assertNotIn("github.token", text)
                # No checkout leaves the token where the pull request's code could read it.
                self.assertEqual(
                    text.count("actions/checkout@"), text.count("persist-credentials: false")
                )
                # A job that asks for more runs for `main` only.
                for job in re.split(r"^  (?=[\w-]+:\n)", _block(text, "jobs"), flags=re.M)[1:]:
                    if re.search(r":\s*write\b", job):
                        self.assertRegex(
                            job,
                            r"\n    if: github\.event_name == 'push' && github\.ref == 'refs/heads/main'",
                        )
        self.assertGreaterEqual(started, 3)


if __name__ == "__main__":
    unittest.main()
