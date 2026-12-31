"""What a release rests on: the install script and how it finds the newest one, the licences in an archive, the one place of the
version, and the workflow the guide shows. The archives themselves are tested by release.yml, from
the archive alone on clean machines (.github/release/smoke.sh and smoke.ps1)."""

import functools
import hashlib
import http.server
import importlib.util
import os
import re
import shutil
import subprocess
import tarfile
import threading
import unittest

import mudtest
from mudtest import REPO, MudTestCase

NEWEST = REPO / ".github" / "release" / "newest.txt"
VERSION = re.search(r"^project\(mudskipper VERSION (\S+) ", (REPO / "CMakeLists.txt").read_text(encoding="utf-8"), re.M)[1]


def steps(text, after, before=None):
    """The steps of a workflow after a line, without the settings that may differ: which commit an
    action is taken from, and what makes the cache key of a run its own."""
    text = text[text.index(after) + len(after):]
    text = text[:text.index(before)] if before else text
    text = re.sub(r"@\S+( # v\S+)?$", "", text, flags=re.M)
    return text.replace("${{ github.run_id }}-", "").strip()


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


class Newest(unittest.TestCase):
    def test_the_release_that_is_installed_is_published(self):
        tag = NEWEST.read_text(encoding="utf-8")
        self.assertRegex(tag, r"\Av\d+\.\d+\.\d+\n\Z")
        tag = tag.strip()
        numbers = [[int(part) for part in version.split(".")] for version in (tag[1:], VERSION)]
        self.assertLessEqual(*numbers, msg="newest.yml writes newest.txt once the release is published")
        # GitHub answers 404 for a draft and for a tag alone.
        archive = f"https://github.com/flicksell/mudskipper/releases/download/{tag}/mud-x86_64-pc-windows-msvc.zip.sha256"
        asked = subprocess.run(["curl", "-sSLI", "--retry", "3", "-o", os.devnull, "-w", "%{http_code}", archive], capture_output=True, text=True)
        self.assertNotEqual(asked.stdout, "404", msg=f"newest.txt names {tag}, which is not published")
        if asked.stdout != "200":
            self.skipTest(f"GitHub does not answer: {asked.stdout} {asked.stderr}")

    def test_which_release_is_the_newest(self):
        spec = importlib.util.spec_from_file_location("newest", NEWEST.with_suffix(".py"))
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)

        def release(tag, draft=False, prerelease=True):
            return {"tag_name": tag, "draft": draft, "prerelease": prerelease}

        # By version, not by date: 0.9.1 can come after 0.10.0.
        published = [release("v0.9.1"), release("v0.10.0"), release("v0.9.0", prerelease=False)]
        self.assertEqual(module.newest(published), "v0.10.0")
        self.assertEqual(module.newest([release("v0.11.0", draft=True), release("nightly"), *published]), "v0.10.0")
        self.assertIsNone(module.newest([release("v0.11.0", draft=True)]))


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

    def pack(self, program, dist):
        """The archive for this machine, with its checksum, in the folder `dist`; its name."""
        machine = os.uname().machine.replace("arm64", "aarch64").replace("amd64", "x86_64")
        name = ("mud-universal-apple-darwin" if os.uname().sysname == "Darwin" else f"mud-{machine}-unknown-linux-musl") + ".tar.gz"
        dist.mkdir(parents=True, exist_ok=True)
        with tarfile.open(dist / name, "w:gz") as packed:
            packed.add(program, "./mud")
        digest = hashlib.sha256((dist / name).read_bytes()).hexdigest()
        (dist / f"{name}.sha256").write_text(f"{digest}  {name}\n", encoding="utf-8")
        return name

    def test_install_takes_the_newest_release_when_all_are_pre_releases(self):
        # A server in place of GitHub's: a file for each address that answers, so that
        # releases/latest is a 404, as GitHub's is when every release is a pre-release.
        www = self.tmp / "www"
        tag = NEWEST.read_text(encoding="utf-8").strip()
        releases = "github.com/flicksell/mudskipper/releases"
        name = self.pack(mudtest.MUD_BINARY, www / releases / "download" / tag)
        named = www / "raw.githubusercontent.com" / "flicksell" / "mudskipper" / "main" / NEWEST.relative_to(REPO)
        named.parent.mkdir(parents=True)
        shutil.copy(NEWEST, named)
        asked = []

        class Server(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *_):
                asked.append(self.path[1:])

            def log_error(self, *_):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Server, directory=str(www)))
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)

        # The script as it is, with a curl that asks this server for every https address.
        tools, home = self.tmp / "tools", self.tmp / "user"
        tools.mkdir()
        home.mkdir()
        (tools / "curl").write_text(f"""#!/bin/sh
for argument; do
  shift
  case $argument in https://*) argument=http://127.0.0.1:{server.server_port}/${{argument#https://}} ;; esac
  set -- "$@" "$argument"
done
exec {shutil.which("curl")} "$@"
""", encoding="utf-8")
        (tools / "curl").chmod(0o755)
        env = {"HOME": str(home), "PATH": f"{tools}:{os.environ['PATH']}"}
        installed = home / ".local" / "bin" / "mud"

        def install(**settings):
            asked.clear()
            return subprocess.run(["sh", str(REPO / "install.sh")], env={**env, **settings}, capture_output=True, text=True, timeout=120)

        latest = subprocess.run([str(tools / "curl"), "-fsSL", f"https://{releases}/latest/download/{name}"], capture_output=True, text=True)
        self.assertIn("404", latest.stderr)
        res = install()
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertIn(f"mud-install: downloading https://{releases}/download/{tag}/{name}\n", res.stdout)
        self.assertEqual(asked, [named.relative_to(www).as_posix(), f"{releases}/download/{tag}/{name}", f"{releases}/download/{tag}/{name}.sha256"])
        self.assertTrue(installed.is_file())

        # Without the name of the newest nothing is installed; who names a release needs it not.
        installed.unlink()
        named.write_text("<html>Sign in</html>\n", encoding="utf-8")
        res = install()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("newest.txt names no release\n", res.stderr)
        named.unlink()
        res = install()
        self.assertNotEqual(res.returncode, 0)
        self.assertIn("which names the newest release\n", res.stderr)
        self.assertFalse(installed.exists())
        res = install(MUD_DOWNLOAD_URL=f"https://{releases}/download/{tag}")
        self.assertEqual(res.returncode, 0, msg=res.stderr)
        self.assertTrue(installed.is_file())

    def test_install_upgrades_in_place_and_keeps_what_works(self):
        dist = self.tmp / "dist"
        home = self.tmp / "user"
        home.mkdir()
        env = {"HOME": str(home), "PATH": os.environ["PATH"], "SHELL": "/bin/zsh", "MUD_DOWNLOAD_URL": dist.as_uri()}
        installed = home / ".local" / "bin" / "mud"

        def install():
            return subprocess.run(["sh", str(REPO / "install.sh")], env=env, capture_output=True, text=True, timeout=120)

        name = self.pack(mudtest.MUD_BINARY, dist)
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
        self.pack(broken, dist)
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
