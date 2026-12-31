"""What every workflow in .github keeps to, since anyone can open a pull request on a public
repository: a token that can only read unless a job that no pull request starts says otherwise, no
text from outside put into a script, and every action by its commit. And that a check still checks
what it names: the files are there, and no push to any branch at all starts one.

The rules say what is allowed and refuse the rest, so that a way to write a workflow that nobody
thought of here is an error too. GitHub reads `.yml` and `.yaml` alike, and so do these tests."""

import os
import re
import subprocess
import sys
import unittest

import workflow_yaml
from mudtest import REPO

GITHUB = REPO / ".github"

# Started by someone who can write to the repository, or, for a pull request, with a token that
# reads and no secrets. All others are refused: `pull_request_target`, `workflow_run` and
# `issue_comment` run for anyone with the repository's own token and secrets.
EVENTS = {"push", "pull_request", "workflow_dispatch", "schedule", "workflow_call", "release"}

# Where an expression may stand: GitHub puts its value into the text before anything reads it, so
# in a script a branch name would be a command. Values go to a script through `env`.
JOB_KEYS = {"name", "if", "runs-on", "needs", "strategy", "container", "env", "outputs", "with",
            "timeout-minutes", "environment", "concurrency", "continue-on-error"}
STEP_KEYS = {"name", "if", "env", "timeout-minutes", "continue-on-error"}
# The inputs of an action that may hold one: an input can be a script, such as that of
# actions/github-script.
INPUTS = {
    "actions/upload-artifact": {"name", "path"},
    "actions/download-artifact": {"name", "path", "pattern"},
    "actions/cache": {"key", "restore-keys"},
    "actions/cache/restore": {"key", "restore-keys"},
    "actions/cache/save": {"key"},
}

# A file of this repository, named in a workflow or in what one runs.
FILE = re.compile(r"(?<![\w/.$}-])(?:tests|docs|src|tools|site|index|examples|corpus|\.github)/[\w./-]*\.\w+")

# The two terms that keep a job from every pull request.
FOR_MAIN = {"github.event_name == 'push'", "github.ref == 'refs/heads/main'"}


def _texts(node):
    """Every text in `node`, keys included."""
    if isinstance(node, dict):
        for key, value in node.items():
            yield key
            yield from _texts(value)
    elif isinstance(node, list):
        for item in node:
            yield from _texts(item)
    elif node is not None:
        yield node


def _expression(node):
    return any("${{" in text for text in _texts(node))


def _secret(text):
    """Whether an expression in `text` may hold a secret or the token. Names in expressions have
    no case, and `github['token']` or `toJSON(github)` is the token as well."""
    text = text.lower()
    if re.search(r"\bsecrets\b|\bgithub\.token\b", text):
        return True
    for expression in re.findall(r"\$\{\{(.*?)\}\}", text, re.S):
        for rest in re.split(r"(?<![\w./'-])github(?![\w-])", expression)[1:]:
            if not re.match(r"\s*\.\s*(?!token\b)[a-z_]", rest):
                return True
    return False


def _more_than_reads(permissions):
    if isinstance(permissions, dict):
        return any(level not in ("read", "none") for level in permissions.values())
    return permissions not in (None, "read-all")


def _only_for_main(condition):
    """Whether a job with this `if` never runs for a pull request: both terms of FOR_MAIN joined
    to all others by `&&`, with nothing around them that could turn the result."""
    condition = (condition or "").strip()
    whole = re.fullmatch(r"\$\{\{(.*)\}\}", condition, re.S)
    condition = whole[1] if whole else condition
    if "||" in condition or "(" in condition or "${{" in condition or re.search(r"!(?!=)", condition):
        return False
    return FOR_MAIN <= {term.strip() for term in condition.split("&&")}


def _events(on):
    if isinstance(on, dict):
        return set(on)
    return set(on) if isinstance(on, list) else {on}


def _any_push(on):
    """Whether a push to every branch starts it: one that merges main brings main's changes along,
    so a filter by files alone does not keep a branch from it."""
    if isinstance(on, dict):
        return "push" in on and not {"branches", "tags"} & set(on["push"] or {})
    return "push" in _events(on)


def _uses(node):
    """Each `uses:` of a workflow or an action, with its line."""
    if isinstance(node, dict):
        for key, value in node.items():
            if key == "uses":
                yield value
            else:
                yield from _uses(value)
    elif isinstance(node, list):
        for item in node:
            yield from _uses(item)


def problems(text, files=()):
    """What is wrong with the workflow or action `text`; `files` are the local ones that are
    checked as well, as `uses:` names them."""
    try:
        read = workflow_yaml.read(text)
    except workflow_yaml.Unsupported as error:
        return [f"not read: {error}"]
    found = []
    lines = text.splitlines()

    for used in _uses(read):
        if used.startswith("./"):
            if used not in files:
                found.append(f"`{used}` is not one of the files checked")
        elif used.startswith("docker://"):
            if not re.search(r"@sha256:[0-9a-f]{64}$", used):
                found.append(f"`{used}` is not an image by its digest")
        elif not re.fullmatch(r"[\w.-]+(/[\w.-]+)+@[0-9a-f]{40}", used):
            found.append(f"`{used}` is not an action by its commit")
        elif not re.search(r"\s# v\d+(\.\d+)*\s*$", lines[used.line - 1]):
            found.append(f"`{used}` does not say its version")

    if "runs" in read:  # an action
        jobs = {"": {"steps": read["runs"].get("steps") or []}}
        if read["runs"].get("using") != "composite":
            found.append("an action that is no list of steps")
        pull_request = True
    else:
        events = _events(read.get("on"))
        for event in sorted(str(event) for event in events - EVENTS):
            found.append(f"started by `{event}`")
        if _any_push(read.get("on")):
            found.append("started by a push to any branch")
        # A called workflow runs with what its caller was started by.
        pull_request = bool(events & {"pull_request", "workflow_call"})
        jobs = read.get("jobs") or {}
        if read.get("permissions") != {"contents": "read"}:
            found.append("the token does more than read, or nothing says that it does not")
        for key, value in read.items():
            if key not in ("env", "concurrency", "run-name", "jobs") and _expression(value):
                found.append(f"an expression in `{key}`")

    for name, job in jobs.items():
        for key, value in job.items():
            if key not in JOB_KEYS | {"steps"} and _expression(value):
                found.append(f"{name}: an expression in `{key}`")
        for step in job.get("steps") or []:
            action = (step.get("uses") or "").split("@")[0]
            for key, value in step.items():
                if key == "with":
                    for given, content in (value or {}).items():
                        if given not in INPUTS.get(action, ()) and _expression(content):
                            found.append(f"{name}: an expression in `{given}` of `{action}`")
                elif key not in STEP_KEYS and _expression(value):
                    found.append(f"{name}: an expression in `{key}`")
            if pull_request and action == "actions/checkout":
                # Else the token is where the code of the pull request can read it.
                if (step.get("with") or {}).get("persist-credentials") != "false":
                    found.append(f"{name}: a checkout that keeps the token")
        if pull_request and _more_than_reads(job.get("permissions")):
            if not _only_for_main(job.get("if")):
                found.append(f"{name}: a token that writes, in a job a pull request can start")

    if pull_request and any(_secret(text) for text in _texts(read)):
        found.append("a secret or the token, where a pull request can start it")
    return found


def _checked():
    """Every workflow and action of the repository: its path, and its name in a `uses:`."""
    files = {}
    for path in sorted(GITHUB.rglob("*")):
        if path.suffix not in (".yml", ".yaml") or path.parent.name == "ISSUE_TEMPLATE":
            continue
        # winget's manifests are YAML too. GitHub runs none: an action is a file named `action`.
        if GITHUB / "release" / "winget" / "manifests" in path.parents and path.stem != "action":
            continue
        place = path.relative_to(REPO).as_posix()
        files[path] = "./" + (place.rsplit("/", 1)[0] if path.stem == "action" else place)
    return files


GOOD = """\
name: Good
on:
  push:
    branches: [main]
  pull_request:
permissions:
  contents: read
jobs:
  build:
    runs-on: ${{ matrix.os }}
    strategy:
      matrix: { os: [ubuntu-24.04, 'macos-15'] }
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0
        with:
          persist-credentials: false
      - name: Test ${{ matrix.os }}
        env:
          BRANCH: ${{ github.head_ref }}
        run: |
          echo "$BRANCH"
  deploy:
    if: github.event_name == 'push' && github.ref == 'refs/heads/main' && vars.DEPLOY == 'true'
    runs-on: ubuntu-24.04
    permissions:
      pages: write
    steps:
      - run: echo deployed
"""


class Workflows(unittest.TestCase):
    def test_every_workflow_and_action_of_the_repository(self):
        files = _checked()
        self.assertIn("./.github/workflows/ci.yml", files.values())
        self.assertIn("./.github/actions/adoption-setup", files.values())
        for path, name in files.items():
            with self.subTest(name):
                self.assertEqual(problems(path.read_text(encoding="utf-8"), set(files.values())), [])

    def test_every_file_that_one_names_is_there(self):
        for path in _checked():
            named = set(FILE.findall(path.read_text(encoding="utf-8")))
            with self.subTest(path.name):
                self.assertEqual([name for name in sorted(named) if not (REPO / name).exists()], [])
        self.assertEqual(FILE.findall("python3 tests/gone.py --out docs/x; see docs/notes/a.md."),
                         ["tests/gone.py", "docs/notes/a.md"])

    @unittest.skipIf(os.name == "nt" or sys.version_info < (3, 11),
                     "the workflows run them on Linux, with Python 3.11's tomllib")
    def test_the_tests_that_a_sweep_starts_with_pass(self):
        files = sorted((REPO / "tests" / "sweep").glob("test_*.py"))
        self.assertGreaterEqual(len(files), 2)
        for path in files:
            with self.subTest(path.name):
                ran = subprocess.run([sys.executable, str(path)], capture_output=True, text=True, errors="replace")
                self.assertEqual(ran.returncode, 0, msg=ran.stderr)

    def test_no_action_lies_elsewhere(self):
        # GitHub runs one from any folder; only those of .github are read above.
        for path in REPO.glob("*/**/action.y*ml"):
            place = path.relative_to(REPO).parts
            if place[0] not in ("build", ".mud"):
                self.assertEqual(place[:2], (".github", "actions"), msg=str(path))

    def test_the_images_a_release_is_built_in_are_the_same_each_time(self):
        text = (GITHUB / "workflows" / "release.yml").read_text(encoding="utf-8")
        build = workflow_yaml.read(text)["jobs"]["build"]
        scripts = "\n".join(step.get("run") or "" for step in build["steps"])
        images = re.findall(r"\b(?:alpine|debian|ubuntu|fedora)[:@]\S+", scripts)
        self.assertEqual(scripts.count("docker run"), len(images))
        self.assertGreaterEqual(len(images), 1)
        for image in images:
            self.assertRegex(image, r"^\w+:[\w.]+@sha256:[0-9a-f]{64}$")

    def bad(self, *changes, expect):
        text = GOOD
        for old, new in changes:
            self.assertEqual(text.count(old), 1, msg=old)
            text = text.replace(old, new)
        found = problems(text)
        self.assertTrue(any(expect in problem for problem in found), msg=f"{found}\n{text}")

    def test_good_is_good(self):
        self.assertEqual(problems(GOOD), [])
        self.assertEqual(problems(GOOD.replace("\n", "\r\n")), [])

    def test_events_that_run_for_anyone_with_the_repositorys_rights(self):
        for event in ("pull_request_target", "workflow_run", "issue_comment", "issues"):
            for new in (f"  {event}:\n", f"  '{event}':\n    types: [opened]\n"):
                with self.subTest(new):
                    self.bad(("  pull_request:\n", new), expect=event)
        trigger = "on:\n  push:\n    branches: [main]\n  pull_request:\n"
        for new in ("on: pull_request_target\n", "on: [push, pull_request_target]\n",
                    "on: { pull_request_target: { types: [opened] } }\n", '"on":\n- pull_request_target\n'):
            with self.subTest(new):
                self.bad((trigger, new), expect="pull_request_target")

    def test_a_push_to_any_branch(self):
        push = "  push:\n    branches: [main]\n"
        for new in ("  push:\n", "  push:\n    paths: [src/**]\n", "  push:\n    branches-ignore: [main]\n"):
            with self.subTest(new):
                self.bad((push, new), expect="a push to any branch")
        self.assertEqual(problems(GOOD.replace(push, "  push:\n    tags: ['v*']\n")), [])

    def test_a_token_that_writes(self):
        top = "permissions:\n  contents: read\njobs:"
        for new in ("permissions: write-all\njobs:", "permissions: { contents: write }\njobs:",
                    "permissions:\n  contents: read\n  packages: write\njobs:", "jobs:"):
            with self.subTest(new):
                self.bad((top, new), expect="the token does more than read")
        for given in ("write-all", "{ contents: write }", "\n      contents: 'write'"):
            with self.subTest(given):
                self.bad(("  build:\n", f"  build:\n    permissions: {given}\n"), expect="a token that writes")

    def test_a_condition_that_lets_a_pull_request_through(self):
        condition = "if: github.event_name == 'push' && github.ref == 'refs/heads/main' && vars.DEPLOY == 'true'"
        main = "github.event_name == 'push' && github.ref == 'refs/heads/main'"
        for new in (f"if: {main} || true", f"if: true || {main}", f"if: ${{{{ {main} || true }}}}",
                    f'if: "!(true && {main} && true)"', "if: github.ref == 'refs/heads/main'",
                    f"if: ${{{{ {main} }}}} text", "if: always()", "timeout-minutes: 5"):
            with self.subTest(new):
                self.bad((condition, new), expect="a token that writes")
        for new in (f"if: {main}", f"if: ${{{{ {main} }}}}", f"if: >-\n      {main.replace(' && ', chr(10) + '      && ')}"):
            with self.subTest(new):
                self.assertEqual(problems(GOOD.replace(condition, new)), [])

    def test_an_expression_in_a_script(self):
        script = "      - run: echo deployed\n"
        attack = "${{ github.event.pull_request.title }}"
        github_script = "actions/github-script@" + "0" * 40
        for new in (
            f"      - run: echo {attack}\n",
            f"      - {{ name: y, run: 'echo {attack}' }}\n",
            f"      - {{name: y, run: \"echo {attack}\"}}\n",
            f"      - name: y\n        'run': echo {attack}\n",
            f"      - \"run\" : echo {attack}\n",
            f"      -\n        run: >-\n          echo\n          {attack}\n",
            f"      - run: echo\n          {attack}\n",
            f"      - run: echo\n        shell: bash -c '{attack}' {{0}}\n",
            f"      - uses: {github_script} # v7.0.1\n        with:\n          script: |\n            log('{attack}')\n",
            f"      - uses: {github_script} # v7.0.1\n        with: {{ script: \"log('{attack}')\" }}\n",
        ):
            with self.subTest(new):
                self.bad((script, new), expect="an expression in")

    def test_what_is_not_read_is_refused(self):
        script = "      - run: echo deployed\n"
        for new in ("      - &step\n        run: echo\n", "      - run: !!str echo\n", "      - *step\n",
                    '      - run: "echo $\\x7b{ github.head_ref }}"\n', "      - run: echo\n      \t- x\n",
                    "      - ? run\n        : echo\n", "      - run: echo\n        run: echo\n",
                    "      - run: echo\n---\non: push\n"):
            with self.subTest(new):
                self.bad((script, new), expect="not read")

    def test_a_secret_where_a_pull_request_can_start_it(self):
        for value in ("${{ secrets.TOKEN }}", "${{ secrets['TOKEN'] }}", "${{ Secrets [ 'TOKEN' ] }}",
                      "${{ toJSON(secrets) }}", "${{ github.token }}", "${{ github['token'] }}",
                      "${{ GitHub . Token }}", "${{ toJSON(github) }}", "${{ github.* }}"):
            with self.subTest(value):
                self.bad(("${{ github.head_ref }}", value), expect="a secret or the token")
        self.bad(("    runs-on: ubuntu-24.04\n", "    secrets: inherit\n    runs-on: ubuntu-24.04\n"),
                 expect="a secret or the token")
        # One that no pull request starts may use both.
        text = GOOD.replace("  pull_request:\n", "").replace("github.head_ref", "secrets.TOKEN")
        self.assertEqual(problems(text), [])

    def test_a_checkout_that_keeps_the_token(self):
        given = "        with:\n          persist-credentials: false\n"
        for new in ("", given.replace("false", "true"), "        with: { fetch-depth: 0 }\n",
                    "        # persist-credentials: false\n"):
            with self.subTest(new):
                self.bad((given, new), expect="keeps the token")

    def test_an_action_that_can_change(self):
        used = "actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4.4.0"
        for new, expect in (("actions/checkout@v4", "by its commit"), ("actions/checkout@main # v4.4.0", "by its commit"),
                            ("actions/checkout@11d5960a # v4.4.0", "by its commit"),
                            (used.split(" #")[0], "does not say its version"),
                            ("docker://alpine:3.22", "by its digest"),
                            ("./.github/actions/other", "not one of the files")):
            with self.subTest(new):
                self.bad((used, new), expect=expect)


if __name__ == "__main__":
    unittest.main()
