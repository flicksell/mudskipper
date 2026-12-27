"""What a release rests on: the install script, the licences in an archive, the one place of the
version, and the workflow the guide shows. The archives themselves are tested by release.yml, from
the archive alone on clean machines (.github/release/smoke.sh and smoke.ps1)."""

import hashlib
import os
import re
import subprocess
import tarfile
import unittest

import mudtest
from mudtest import REPO, MudTestCase

VERSION = re.search(r"^project\(mudskipper VERSION (\S+) ", (REPO / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]


def steps(text, after, before=None):
    """The steps of a workflow after a line, without the settings that may differ: which commit an
    action is taken from, and what makes the cache key of a run its own."""
    text = text[text.index(after) + len(after):]
    text = text[:text.index(before)] if before else text
    text = re.sub(r"@\S+( # v\S+)?$", "", text, flags=re.M)
    return text.replace("${{ github.run_id }}-${{ github.run_attempt }}-", "").strip()


class Guide(unittest.TestCase):
    def test_the_workflow_of_the_guide_is_the_one_that_is_run(self):
        page = (REPO / "docs" / "continuous-integration.md").read_text(encoding="utf-8")
        page = page.split("```yaml\n")[1].split("```")[0]
        run = (REPO / ".github" / "workflows" / "ci-example.yml").read_text(encoding="utf-8")
        marks = "# --- the page's steps\n", "# --- end of the page's steps"
        self.assertEqual(run.count(marks[0]), 2)
        shown = steps(page, "          path: project\n")
        self.assertIn("mud test", shown)
        for part in run.split("  second:\n"):
            self.assertEqual(steps(part, *marks), shown)

    def test_the_guide_and_the_notes_are_of_this_version(self):
        page = (REPO / "docs" / "continuous-integration.md").read_text(encoding="utf-8")
        self.assertIn(f"MUD_VERSION: v{VERSION}\n", page)
        self.assertIn(f"/releases/download/v{VERSION}\n", page)
        self.assertTrue((REPO / "docs" / "notes" / f"release-{VERSION}.md").is_file())
        self.assertIn(f"## {VERSION}", (REPO / "CHANGELOG.md").read_text(encoding="utf-8"))


class Version(MudTestCase):
    def test_it_comes_from_the_one_place(self):
        shown = self.mud("--version")
        self.assertOk(shown)
        self.assertRegex(shown.out, rf"^mud {re.escape(VERSION)} \(([0-9a-f]{{12}} )?\S+-\S+\)\n$")


@unittest.skipIf(os.name == "nt", "shell scripts; release.yml tests install.ps1")
class Scripts(MudTestCase):
    def licences(self, target):
        out = self.tmp / "licences"
        subprocess.run(["sh", str(REPO / ".github" / "release" / "licences.sh"), str(out), target], check=True)
        return out.read_text(encoding="utf-8")

    def test_the_licences_of_all_that_is_compiled_in(self):
        texts = self.licences("x86_64-unknown-linux-musl")
        folders = {path.name for path in (REPO / "third_party").iterdir() if path.is_dir()} - {"doctest"}
        for name in folders:
            with self.subTest(name):
                self.assertIn(f"= {name}\n", texts)
                self.assertIn((REPO / "third_party" / name / "LICENSE").read_text(encoding="utf-8"), texts)
        self.assertNotIn("= musl\n", self.licences("universal-apple-darwin"))

    def test_install_upgrades_in_place_and_keeps_what_works(self):
        dist = self.tmp / "dist"
        dist.mkdir()
        machine = os.uname().machine.replace("arm64", "aarch64").replace("amd64", "x86_64")
        name = ("mud-universal-apple-darwin" if os.uname().sysname == "Darwin" else f"mud-{machine}-unknown-linux-musl") + ".tar.gz"

        def archive(program):
            with tarfile.open(dist / name, "w:gz") as packed:
                packed.add(program, "./mud")
            digest = hashlib.sha256((dist / name).read_bytes()).hexdigest()
            (dist / f"{name}.sha256").write_text(f"{digest}  {name}\n", encoding="utf-8")

        home = self.tmp / "user"
        home.mkdir()
        env = {"HOME": str(home), "PATH": os.environ["PATH"], "SHELL": "/bin/zsh", "MUD_DOWNLOAD_URL": dist.as_uri()}
        installed = home / ".local" / "bin" / "mud"

        def install():
            return subprocess.run(["sh", str(REPO / "install.sh")], env=env, capture_output=True, text=True, timeout=120)

        archive(mudtest.MUD_BINARY)
        first = install()
        self.assertEqual(first.returncode, 0, msg=first.stderr)
        self.assertIn(f"mud-install: installed mud {VERSION} (", first.stdout)
        self.assertNotIn("in place of", first.stdout)
        self.assertIn(f'export PATH="{installed.parent}:$PATH"', first.stdout)
        self.assertIn(f'rm -rf "{home}/.mud" "{installed}"', first.stdout)
        again = install()
        self.assertEqual(again.returncode, 0, msg=again.stderr)
        self.assertIn(f"to {installed}, in place of mud {VERSION} (", again.stdout)
        works = installed.read_bytes()

        # One that does not run here, and one that is not what the checksum says.
        broken = self.tmp / "broken"
        broken.write_text("#!/bin/sh\nexit 1\n", encoding="utf-8")
        broken.chmod(0o755)
        archive(broken)
        res = install()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("does not run on this machine", res.stderr)
        with open(dist / name, "ab") as file:
            file.write(b"x")
        res = install()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("does not match", res.stderr)
        self.assertEqual(installed.read_bytes(), works)
        self.assertEqual([path.name for path in installed.parent.iterdir()], ["mud"])


if __name__ == "__main__":
    unittest.main()
