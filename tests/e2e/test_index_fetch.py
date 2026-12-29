"""The index fetched from a git repository, when it is refreshed, and the index entries mud.lock
records (docs/contracts/index.md, "Where it comes from"; lockfile.md, "Index entries").
The index source is a local git repository: never the network."""

import os
import shutil
import subprocess
import time
import unittest

import mudtest
from mudtest import MudTestCase, write_index


def manifest(rest=""):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n{rest}'


OPTS_MAIN = (
    '#include <cstdio>\n#include "basic_opts.hpp"\n'
    'int main() { std::printf("%d\\n", basic_opts_num()); return 0; }\n'
)


class IndexFetchTest(MudTestCase):
    def index_repo(self, entries):
        """Writes `entries` ({name: {key: value}}) as the index in the folder `registry` of the git
        repository <tmp>/index-repo, replacing what was there, and commits. Returns the MUD_INDEX
        value that names that folder of its `main` branch."""
        repo = self.tmp / "index-repo"
        folder = repo / "registry"
        if not repo.exists():
            folder.mkdir(parents=True)
            self._git(repo, "init", "--quiet")
            self._git(repo, "symbolic-ref", "HEAD", "refs/heads/main")
            (repo / "README.md").write_text("an index\n", encoding="utf-8")
        shutil.rmtree(folder / "libraries", ignore_errors=True)
        write_index(folder, entries)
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

    def add_to_index(self, files, index_format=None):
        """Appends to files of the index of index_repo, each by its path, gives it `index_format`, and
        commits. Returns its folder."""
        repo = self.tmp / "index-repo"
        for path, text in files.items():
            file = repo / "registry" / path
            before = file.read_text(encoding="utf-8") if file.exists() else ""
            file.write_text(before + text, encoding="utf-8", newline="\n")
        if index_format is not None:
            (repo / "registry" / "FORMAT").write_text(f"{index_format}\n", encoding="utf-8", newline="\n")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "more")
        return repo / "registry"

    LIBRARY, SOURCE = "libraries/basic-opts/library.toml", "libraries/basic-opts/versions/1.0.0/source.toml"

    def test_keys_of_a_newer_index_are_ignored_in_a_fetched_copy_and_refused_in_a_folder(self):
        source = self.index_repo({"basic-opts": self.opts_entry(10)})
        env = self.env_with(source)
        proj = self.make_project("app", {"mud.toml": manifest('\n[dependencies]\nbasic-opts = "1.0.0"\n'),
                                         "src/main.cpp": OPTS_MAIN})
        self.assertOk(self.mud("run", cwd=proj, env=env))
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        [built] = self.entries("basic-opts")

        folder = self.add_to_index({self.LIBRARY: '\n[new-table]\nwhat = "it is"\n\n[linux]\nnew-setting = [1]\n'
                                                  "\n[macos]\nnew-setting = [1]\n\n[windows]\nnew-setting = [1]\n",
                                    self.SOURCE: 'new-own = "it is"\n'})
        res = self.mud("index", "update", env=env)
        self.assertOk(res)
        self.assertNotIn("new-", res.err)
        # Pinned again from it: the same lockfile, and the same build.
        (proj / "mud.lock").unlink()
        shutil.rmtree(proj / ".mud")
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "10\n")
        self.assertNotIn("warning", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        self.assertEqual([entry.path for entry in self.entries("basic-opts")], [built.path])

        # The same files in the folder somebody works on.
        env = self.env()
        env["MUD_REGISTRY"] = str(folder)
        for file, key in ((self.SOURCE, "new-own"), (self.LIBRARY, "new-table")):
            with self.subTest(file):
                text = (folder / file).read_text(encoding="utf-8")
                line = next(n for n, row in enumerate(text.splitlines(), 1) if key in row)
                res = self.mud("build", cwd=proj, env=env)
                self.assertExit(res, 1)
                self.assertIn(f"{file}:{line}: unknown key `{key}`", res.err)
                # Without them, the next one is found.
                (folder / file).write_text(text.split("\n[new-table]")[0].split("new-own")[0], encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_an_index_that_needs_a_newer_mud_is_not_taken_and_said_once(self):
        source = self.index_repo({"basic-opts": self.opts_entry(10)})
        env = self.env_with(source)
        self.assertOk(self.mud("index", "update", env=env))
        # The next format, laid out in a way that this mud cannot read.
        self.index_repo({"basic-opts": self.opts_entry(99), "basic-leaf": self.leaf_entry()})
        self.add_to_index({self.LIBRARY: "= not TOML any more\n"}, index_format=2)
        says = "the newest index needs a newer mud, and this one goes on with the index it has"
        update = "to update mud: https://github.com/flicksell/mudskipper/releases"
        proj = self.make_project("app", {"mud.toml": manifest(), "src/main.cpp": OPTS_MAIN})
        res = self.mud("add", "basic-opts", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual([line for line in res.err.splitlines() if "warning" in line], [f"warning: {says}; {update}"])
        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "10\n")
        # Asked again, and not said again.
        for command in (("update",), ("remove", "basic-opts"), ("add", "basic-opts"), ("build",)):
            res = self.mud(*command, cwd=proj, env=env)
            self.assertOk(res)
            self.assertNotIn("newer mud", res.err)
            self.assertNotIn("warning", res.err)
        # But to who asks for the newest index, and to who asks how things are.
        for _ in range(2):
            res = self.mud("index", "update", env=env)
            self.assertExit(res, 1)
            self.assertIn(f"error: {says}\n  help: {update}\n", res.err)
        doctor = self.mud("doctor", env=env)
        self.assertRegex(doctor.out, r"(?m)^warn +index +fetched from .*, 1 libraries; the newest one needs a newer mud; "
                                     r"fix: update mud: https://github.com/flicksell/mudskipper/releases$")
        # A still newer one is another; one that this mud reads ends it.
        self.add_to_index({}, index_format=3)
        self.assertIn(says, self.mud("update", cwd=proj, env=env).err)
        self.assertNotIn(says, self.mud("update", cwd=proj, env=env).err)
        self.add_to_index({}, index_format=1)
        self.index_repo({"basic-opts": self.opts_entry(99)})
        self.assertOk(self.mud("update", cwd=proj, env=env))
        self.assertIn("BASIC_NUM = 99", (proj / "mud.lock").read_text(encoding="utf-8"))
        self.assertNotIn("newer mud", self.mud("doctor", env=env).out)
        # A folder somebody works on says what is wrong.
        env = self.env()
        env["MUD_REGISTRY"] = str(self.add_to_index({}, index_format=2))
        res = self.mud("build", cwd=proj, env=env)
        self.assertExit(res, 1)
        self.assertIn("FORMAT: the index has format 2, and this mud reads up to 1", res.err)

    def test_what_the_index_lacks_may_be_in_the_one_that_needs_a_newer_mud(self):
        source = self.index_repo({"basic-opts": self.opts_entry(10)})
        env = self.env_with(source)
        self.assertOk(self.mud("index", "update", env=env))
        may = ("the newest index may have it, and needs a newer mud: "
               "https://github.com/flicksell/mudskipper/releases\n")
        # A library whose own CMake asks for one that no index here has.
        asks, _ = self.lib_repo("basic-mid")
        asks_rev = self.lib_commit("basic-mid", {"CMakeLists.txt": (
            "cmake_minimum_required(VERSION 3.20)\nproject(asks C)\nfind_package(Nowhere REQUIRED)\n")})
        main = {"src/main.cpp": "int main() { return 0; }\n"}
        empty = self.make_project("empty", {"mud.toml": manifest(), **main})

        def project(name, line):
            return self.make_project(name, {"mud.toml": manifest(f"\n[dependencies]\n{line}\n"), **main})

        cases = (
            (("add", "newlib"), empty, "`newlib` is not in the index"),
            (("add", "basic-opts@1.5"), empty, "the index has no version 1.5 of `basic-opts`"),
            (("info", "newlib"), empty, "`newlib` is not in the index"),
            (("info", "basic-opts@1.5"), empty, "the index has no version 1.5 of `basic-opts`"),
            (("build",), project("name", 'newlib = "1"'), "`newlib` is not in the index"),
            (("build",), project("high", 'basic-opts = "1.5"'), "`basic-opts` asks for version 1.5 or higher"),
            (("build",), project("asks", f'asks = {{ git = "{asks}", rev = "{asks_rev}" }}'),
             "which is neither a dependency nor in the index"),
        )

        def errors(quiet=()):
            found = []
            for command, folder, message in cases:
                res = self.mud(*command, *quiet, cwd=folder, env=env)
                self.assertNotEqual(res.code, 0, msg=repr(res))
                self.assertIn(message, res.err)
                found.append(res.err)
            return found

        # The index has nothing newer: nothing is said of one.
        for text in errors():
            self.assertNotIn("newer mud", text)
        self.add_to_index({}, index_format=2)
        self.assertExit(self.mud("index", "update", env=env), 1)
        for (command, _, _), text in zip(cases, errors()):
            with self.subTest(command):
                self.assertEqual(text.count(may), 1, msg=text)
                self.assertRegex(text.splitlines()[-1], "^  help: ")
        # Also when the line that says it once was not shown.
        [note] = (self.home / "index").glob("*/newer")
        note.unlink()
        self.assertIn(may, self.mud("add", "newlib", "--quiet", cwd=empty, env=env).err)
        # Another error says nothing of it.
        res = self.mud("remove", "newlib", cwd=empty, env=env)
        self.assertExit(res, 2)
        self.assertNotIn("newer mud", res.err)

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
        self.index_repo({"basic-leaf": {**self.leaf_entry(), "targets": "a new way to say them"}})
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

    def test_the_table_of_what_entries_install_is_fetched_with_the_index(self):
        source = self.index_repo({"basic-leaf": self.leaf_entry()})
        repo = self.tmp / "index-repo"
        (repo / "registry" / "measured").mkdir()
        (repo / "registry" / "measured" / "installs.txt").write_text(
            "basic-leaf 1.0.0 include=weirdhdr\n", encoding="utf-8")
        # What mud does not read is not downloaded.
        (repo / "registry" / "libraries" / "basic-leaf" / "notes.md").write_text("a note\n", encoding="utf-8")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "what entries install")
        env = self.env_with(source)
        res = self.mud("index", "update", env=env)
        self.assertOk(res)
        self.assertIn("1 libraries", res.err)
        proj = self.make_project(
            "app", {"mud.toml": manifest(),
                    "src/main.cpp": "#include <weirdhdr/x.h>\nint main() { return 0; }\n"})
        res = self.mud("build", cwd=proj, env=env)
        self.assertExit(res, 1)
        self.assertIn("mud add basic-leaf", res.err)
        [copy] = [path for path in (self.home / "index").glob("*/*") if path.is_dir()]
        self.assertEqual(
            sorted(path.relative_to(copy).as_posix() for path in copy.rglob("*") if path.is_file()),
            ["libraries/basic-leaf/library.toml", "libraries/basic-leaf/versions/1.0.0/source.toml",
             "measured/installs.txt"])

    @unittest.skipIf(os.name == "nt", "the git that waits is a shell script")
    def test_a_process_that_waited_for_a_refresh_uses_its_result(self):
        env = self.env_with(self.index_repo({"basic-leaf": self.leaf_entry()}))
        # A git whose clone waits until the test lets it go, and notes that it ran. The first one
        # fails when the test says so.
        bin_dir = self.tmp / "bin"
        bin_dir.mkdir()
        go, clones, broken = (self.tmp / name for name in ("go", "clones", "broken"))
        script = bin_dir / "git"
        script.write_text(
            "#!/bin/sh\n"
            'case " $* " in *" clone "*)\n'
            f'  echo x >> "{clones}"\n'
            f'  i=0; while [ ! -e "{go}" ] && [ $i -lt 300 ]; do sleep 0.1; i=$((i+1)); done\n'
            f'  if [ -e "{broken}" ]; then rm "{broken}"; exit 1; fi;;\n'
            "esac\n"
            f'exec "{shutil.which("git")}" "$@"\n', encoding="utf-8")
        script.chmod(0o755)
        env["PATH"] = f"{bin_dir}{os.pathsep}{env['PATH']}"

        def two_updates():
            """The exit codes of an update and of one that waits for it, and the clones made."""
            for path in (go, clones):
                path.unlink(missing_ok=True)
            command = [str(mudtest.MUD_BINARY), "index", "update"]
            first = subprocess.Popen(command, env=env, cwd=self.tmp, stderr=subprocess.PIPE, text=True)
            deadline = time.time() + 30
            while not clones.exists() and time.time() < deadline:
                time.sleep(0.02)
            second = subprocess.Popen(command, env=env, cwd=self.tmp, stderr=subprocess.PIPE, text=True)
            self.assertIn("Waiting for another mud process", second.stderr.readline())
            go.touch()
            first_err, second_err = first.communicate(timeout=60)[1], second.communicate(timeout=60)[1]
            self.assertEqual(second.returncode, 0, msg=second_err)
            return first.returncode, len(clones.read_text().splitlines()), first_err + second_err

        code, count, err = two_updates()
        self.assertEqual((code, count), (0, 1), msg=err)
        # One that failed leaves no result to use.
        broken.touch()
        code, count, err = two_updates()
        self.assertEqual((code, count), (1, 2), msg=err)

    def test_a_copy_that_does_not_load_is_not_said_to_be_in_use(self):
        env = self.env_with(self.index_repo({"basic-leaf": self.leaf_entry()}))
        self.assertOk(self.mud("index", "update", env=env))
        used = self.mud("doctor", env=env)
        self.assertRegex(used.out, r"(?m)^ok    index     fetched from .*, 1 libraries, ")
        # As a mud finds it that is older than the one which fetched it.
        (copy,) = (self.home / "index").glob("*/*/libraries/basic-leaf/library.toml")
        copy.chmod(0o644)
        copy.write_text(
            copy.read_text(encoding="utf-8") + "targets = 1\n", encoding="utf-8"
        )
        doctor = self.mud("doctor", env=env)
        self.assertIn("the fetched index does not load", doctor.err)
        self.assertRegex(doctor.out, r"(?m)^warn  index     built into mud, .*; fix: ")
        info = self.mud("info", "zlib", env=env)
        self.assertOk(info)
        self.assertRegex(info.out, r"(?m)^  from +the index built into mud$")

    def test_an_update_puts_a_damaged_copy_right(self):
        """The index has nothing newer, so what is fetched is the commit the copy is of."""
        env = self.env_with(self.index_repo({"basic-leaf": {**self.leaf_entry(), "files": {"x.txt": "x\n"}}}))
        self.assertOk(self.mud("index", "update", env=env))
        [placed] = (self.home / "index").glob("*/*/libraries/basic-leaf/versions/*/files/x.txt")
        library = placed.parents[3] / "library.toml"
        good = library.read_bytes()
        placed.unlink()
        library.write_bytes(b"")
        self.assertIn("the fetched index does not load", self.mud("doctor", env=env).err)
        self.assertOk(self.mud("index", "update", env=env))
        self.assertEqual((library.read_bytes(), placed.read_bytes()), (good, b"x\n"))
        self.assertRegex(self.mud("doctor", env=env).out, r"(?m)^ok    index     fetched from ")

    def test_a_link_in_an_index_is_an_error(self):
        """Not the folder it leads to, and not passed over: a patch would be missing."""
        good = self.env_with(self.index_repo({"basic-leaf": self.leaf_entry()}))
        self.assertOk(self.mud("index", "update", env=good))
        repo = self.tmp / "index-repo"
        target = self.tmp / "target"
        target.write_text("../../elsewhere", encoding="utf-8")
        link = self._git(repo, "hash-object", "-w", str(target))
        leaf = "registry/libraries/basic-leaf"
        for path, source in ((f"{leaf}/versions/1.0.0/patches", good["MUD_INDEX"]),
                             (f"{leaf}/versions/2.0.0", good["MUD_INDEX"]),
                             ("registry/libraries/other", good["MUD_INDEX"]),
                             ("other", f"{repo.as_uri()}#main:other")):
            with self.subTest(path):
                # Written into the commit, since not every system lets a user make a link.
                self._git(repo, "update-index", "--add", "--cacheinfo", f"120000,{link},{path}")
                self._git(repo, "commit", "--quiet", "--message", "a link")
                res = self.mud("index", "update", env=self.env_with(source))
                self.assertExit(res, 1)
                self.assertIn(f"it holds a symbolic link: {path}", res.err)
                self._git(repo, "update-index", "--force-remove", path)
        # One that mud does not read is nothing to it.
        self._git(repo, "update-index", "--add", "--cacheinfo", f"120000,{link},{leaf}/example/data")
        self._git(repo, "commit", "--quiet", "--message", "an example's link")
        self.assertOk(self.mud("index", "update", env=good))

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
