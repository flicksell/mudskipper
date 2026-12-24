"""The index fetched from a git repository, when it is refreshed, and the index entries mud.lock
records (docs/contracts/index.md, "Where it comes from"; lockfile.md, "Index entries").
The index source is a local git repository: never the network."""

import os
import shutil
import time

from mudtest import MudTestCase, _toml_key, _toml_value


def manifest(rest=""):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n{rest}'


OPTS_MAIN = (
    '#include <cstdio>\n#include "basic_opts.hpp"\n'
    'int main() { std::printf("%d\\n", basic_opts_num()); return 0; }\n'
)


class IndexFetchTest(MudTestCase):
    def index_repo(self, entries):
        """Writes `entries` ({name: {key: value}}) as registry/<name>.toml of the git repository
        <tmp>/index-repo, replacing what was there, and commits. Returns the MUD_INDEX value
        that names that folder of its `main` branch."""
        repo = self.tmp / "index-repo"
        folder = repo / "registry"
        if not repo.exists():
            folder.mkdir(parents=True)
            self._git(repo, "init", "--quiet")
            self._git(repo, "symbolic-ref", "HEAD", "refs/heads/main")
            (repo / "README.md").write_text("an index\n", encoding="utf-8")
        for old in folder.glob("*.toml"):
            old.unlink()
        for name, entry in entries.items():
            text = "".join(
                f"{_toml_key(key)} = {_toml_value(value)}\n"
                for key, value in {"name": name, **entry}.items()
            )
            (folder / f"{name}.toml").write_text(text, encoding="utf-8")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--allow-empty", "--message", "index")
        return f"{repo.as_uri()}#main:registry"

    def opts_entry(self, num):
        if not hasattr(self, "_opts"):
            self._opts = self.lib_repo("basic-opts")
        url, rev = self._opts
        return {
            "version": "1.0.0",
            "git": url,
            "tag": "v1",
            "rev": rev,
            "options": {"BASIC_NUM": num},
        }

    def leaf_entry(self):
        if not hasattr(self, "_leaf"):
            self._leaf = self.lib_repo("basic-leaf")
        url, rev = self._leaf
        return {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}

    def env_with(self, source):
        env = self.env()
        env["MUD_INDEX"] = source
        return env

    def test_a_locked_build_does_not_change_or_fetch_when_the_index_moves(self):
        source = self.index_repo({"basic-opts": self.opts_entry(10)})
        env = self.env_with(source)
        proj = self.make_project("app", {"mud.toml": manifest(), "src/main.cpp": OPTS_MAIN})

        res = self.mud("add", "basic-opts", cwd=proj, env=env)
        self.assertOk(res)
        self.assertIn("Updating index from", res.err)
        self.assertIn("Adding basic-opts", res.err)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn("version = 2\n", lock)
        self.assertIn("entry = '''\nname = \"basic-opts\"\n", lock)
        self.assertIn("BASIC_NUM = 10", lock)

        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "10\n")
        self.assertNotIn("Updating index", res.err)

        # The index moves on and is fetched: the locked project builds as before.
        self.index_repo({"basic-opts": self.opts_entry(99)})
        res = self.mud("index", "update", env=env)
        self.assertOk(res)
        self.assertIn("Finished index at", res.err)
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "10\n")
        self.assertNotIn("Updating index", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        self.assertEqual(len(self.entries("basic-opts")), 1)

        # Nor does it need the source.
        shutil.move(self.tmp / "index-repo", self.tmp / "index-repo-away")
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "10\n")
        self.assertEqual(res.err.count("warning"), 0, msg=res.err)
        shutil.move(self.tmp / "index-repo-away", self.tmp / "index-repo")

        # `mud info` reads the fetched copy, as a build does.
        res = self.mud("info", "basic-opts", env=env)
        self.assertOk(res)
        self.assertIn("the index fetched from", res.out)

        # A recorded entry that names another source, as a hand-edited mud.lock would, is not
        # used: the index's entry and pin answer.
        evil_url, evil_rev = self.lib_repo("basic-leaf", tag="v9")
        tampered = lock.replace(self._opts[0], evil_url).replace(self._opts[1], evil_rev)
        (proj / "mud.lock").write_text(tampered, encoding="utf-8")
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "99\n")
        self.assertNotIn(evil_url, (proj / "mud.lock").read_text(encoding="utf-8"))
        (proj / "mud.lock").write_text(lock, encoding="utf-8")

        # `mud update` takes the newest index, and its settings.
        res = self.mud("update", cwd=proj, env=env)
        self.assertOk(res)
        self.assertIn("Updating index from", res.err)
        self.assertIn("BASIC_NUM = 99", (proj / "mud.lock").read_text(encoding="utf-8"))
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "99\n")

    def test_a_name_the_copy_lacks_refreshes_and_a_failed_refresh_is_a_warning(self):
        source = self.index_repo({"basic-leaf": self.leaf_entry()})
        env = self.env_with(source)
        res = self.mud("index", "update", env=env)
        self.assertOk(res)
        self.assertIn("1 libraries", res.err)
        [attempted] = list((self.home / "index").glob("*/attempted"))

        # A name the copy has, not pinned yet, with a fresh copy: no refresh.
        self.index_repo({"basic-leaf": self.leaf_entry(), "basic-opts": self.opts_entry(7)})
        leaf = self.make_project(
            "leaf", {"mud.toml": manifest('\n[dependencies]\nbasic-leaf = "1"\n'),
                     "src/main.cpp": "int main() { return 0; }\n"})
        res = self.mud("build", cwd=leaf, env=env)
        self.assertOk(res)
        self.assertNotIn("Updating index", res.err)
        # With a copy older than a day, it is refreshed first.
        (leaf / "mud.lock").unlink()
        day_ago = time.time() - 25 * 3600
        os.utime(attempted, (day_ago, day_ago))
        res = self.mud("build", cwd=leaf, env=env)
        self.assertOk(res)
        self.assertIn("Updating index from", res.err)

        # A name the copy lacks: refreshed whatever its age.
        alt_url, alt_rev = self.lib_repo("basic-leaf-alt")
        self.index_repo({"basic-leaf": self.leaf_entry(), "basic-opts": self.opts_entry(7),
                         "basic-leaf-alt": {"version": "1.0.0", "git": alt_url, "rev": alt_rev}})
        alt = self.make_project(
            "alt", {"mud.toml": manifest('\n[dependencies]\nbasic-leaf-alt = "1"\n'),
                    "src/main.cpp": "int main() { return 0; }\n"})
        res = self.mud("build", cwd=alt, env=env)
        self.assertOk(res)
        self.assertIn("Updating index from", res.err)

        # The source cannot be reached: a warning, and the local copy answers.
        shutil.move(self.tmp / "index-repo", self.tmp / "index-repo-away")
        other = self.make_project("other", {"mud.toml": manifest()})
        res = self.mud("add", "basic-leaf", cwd=other, env=env)
        self.assertOk(res)
        self.assertIn("warning: cannot fetch", res.err)
        self.assertIn("Adding basic-leaf", res.err)
        # With no copy fetched yet, the built-in index answers.
        res = self.mud("add", "fmt", cwd=other, env=self.env_with(str(self.tmp / "nowhere")))
        self.assertOk(res)
        self.assertIn("warning: cannot fetch", res.err)
        # Asked for explicitly, a failed fetch is an error.
        res = self.mud("index", "update", env=env)
        self.assertExit(res, 1)
        self.assertErrorFormat(res)

    def test_an_index_this_mud_cannot_load_is_not_used(self):
        source = self.index_repo({"basic-leaf": self.leaf_entry()})
        env = self.env_with(source)
        self.assertOk(self.mud("index", "update", env=env))
        self.index_repo({"basic-leaf": {**self.leaf_entry(), "from-the-future": True}})
        res = self.mud("index", "update", env=env)
        self.assertExit(res, 1)
        self.assertIn("cannot use the index fetched", res.err)
        # The copy in use stays.
        proj = self.make_project("app", {"mud.toml": manifest()})
        res = self.mud("add", "basic-leaf", cwd=proj, env=env)
        self.assertOk(res)
        self.assertIn("warning: cannot use the index fetched", res.err)

        for env_name, value in (("MUD_INDEX", "builtin"), ("MUD_REGISTRY", str(self.tmp))):
            env = self.env()
            env[env_name] = value
            res = self.mud("index", "update", env=env)
            self.assertExit(res, 2)
            self.assertErrorFormat(res, require_help=True)

    def test_a_copy_that_does_not_load_is_not_said_to_be_in_use(self):
        env = self.env_with(self.index_repo({"basic-leaf": self.leaf_entry()}))
        self.assertOk(self.mud("index", "update", env=env))
        used = self.mud("doctor", env=env)
        self.assertRegex(used.out, r"(?m)^ok    index     fetched from .*, 1 libraries, ")
        # As a mud older than the index finds it.
        (copy,) = (self.home / "index").glob("*/*/basic-leaf.toml")
        copy.chmod(0o644)
        copy.write_text(
            copy.read_text(encoding="utf-8") + "from-the-future = 1\n", encoding="utf-8"
        )
        doctor = self.mud("doctor", env=env)
        self.assertIn("the fetched index does not load", doctor.err)
        self.assertRegex(doctor.out, r"(?m)^warn  index     built into mud, .*; fix: ")
        info = self.mud("info", "zlib", env=env)
        self.assertOk(info)
        self.assertRegex(info.out, r"(?m)^  from +the index built into mud$")

    def test_a_lockfile_without_entries_still_builds_and_records_them(self):
        url, rev = self.lib_repo("basic-leaf")
        entry = {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}
        self.registry({"basic-leaf": entry})
        old_lock = (
            "# Generated by mud. Do not edit.\nversion = 1\n\n[[package]]\n"
            f'name = "basic-leaf"\nversion = "1.0.0"\nsource = "git+{url}?tag=v1#{rev}"\n'
        )
        proj = self.make_project(
            "app", {"mud.toml": manifest('\n[dependencies]\nbasic-leaf = "1"\n'),
                    "mud.lock": old_lock, "src/main.cpp": "int main() { return 0; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertTrue(lock.startswith("# Generated by mud. Do not edit.\nversion = 2\n"), lock)
        self.assertIn(old_lock.split("\n\n", 1)[1], lock)
        self.assertIn("entry = '''\nname = \"basic-leaf\"\n", lock)
