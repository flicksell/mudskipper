"""What a project's folder may make mud do: the `.mud/` it brings, the repository it is in, links
in it, and a mud.toml above it (generated-cmake.md, "The `.mud` folder"; cli.md, "The project's
folder"; store.md, "Running git"). Each file is one that a clone or an unpacked archive can hold."""

import os
import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

import mudtest
from mudtest import (AS_ROOT, CAN_SUDO, MudTestCase, contents, folder_links, is_link,
                     own_by_another, short_path)


class ProjectFolder(MudTestCase):
    def _link(self, target, link):
        if Path(target).is_dir():
            folder_links()["symbolic link"](target, link)
            return
        try:
            os.symlink(target, link)
        except OSError as error:
            self.skipTest(f"cannot make symbolic links here: {error}")

    def _victim(self):
        """Folders outside the project that links in it point at, and what they hold."""
        victim = self.tmp / "victim"
        (victim / "dev").mkdir(parents=True)
        (victim / "dev" / "thesis.txt").write_text("precious\n", encoding="utf-8")
        (victim / "otherproj").mkdir()
        (victim / "otherproj" / "CMakeLists.txt").write_text("project(mine)\n", encoding="utf-8")
        (victim / "shared.toml").write_text("# theirs\n", encoding="utf-8")
        return victim

    def test_links_in_the_mud_folder_are_refused_and_never_followed(self):
        """Building a cloned project neither writes nor deletes through a link it has under .mud,
        and `mud clean` takes the link away, not what it leads to."""
        victim = self._victim()
        before = contents(victim)
        cases = {
            ".mud": victim,
            ".mud/build": victim,
            ".mud/build/dev": victim / "dev",
            ".mud/gen": victim / "otherproj",
            ".mud/toolchain": victim / "otherproj",
            ".mud/machine-pc": victim,
            ".mud/pc": victim,
            ".mud/src": victim,
            ".mud/anything": victim,
            ".mud/build/dev/.mud-hook": victim / "dev",
            ".mud/build/dev/.cmake": victim / "dev",
        }
        for kind, make in folder_links().items():
            for number, (link, target) in enumerate(cases.items()):
                with self.subTest(kind=kind, link=link):
                    proj = self.tmp / f"{kind.split()[0]}{number}"
                    shutil.copytree(mudtest.FIXTURES / "exe-only", proj)
                    (proj / link).parent.mkdir(parents=True, exist_ok=True)
                    make(target, proj / link)
                    for command in ("build", "status", "test"):
                        res = self.mud(command, cwd=proj)
                        self.assertExit(res, 1)
                        message, _ = self.assertErrorFormat(res, require_help=True)
                        self.assertIn(f"`{link}` in ", message)
                        self.assertIn(f"is a {kind}", message)
                    self.assertEqual(contents(victim), before)
                    self.assertOk(self.mud("clean", cwd=proj))
                    self.assertEqual(contents(victim), before)
                    self.assertFalse(is_link(proj / link))
            self.assertOk(self.mud("build", cwd=proj))
            self.assertEqual(contents(victim), before)

    def test_a_link_to_a_file_in_the_mud_folder_is_refused(self):
        victim = self._victim()
        (victim / "file").write_text("{}\n", encoding="utf-8")
        before = contents(victim)
        for number, link in enumerate((".mud/lock", ".mud/state.json", ".mud/mud.lock",
                                       ".mud/.gitignore", ".mud/gen/CMakeLists.txt")):
            # Where the link leads there is a file, and there is none yet.
            for target in ("file", "missing"):
                with self.subTest(link=link, target=target):
                    proj = self.tmp / f"{target}{number}"
                    shutil.copytree(mudtest.FIXTURES / "exe-only", proj)
                    (proj / link).parent.mkdir(parents=True, exist_ok=True)
                    self._link(victim / target, proj / link)
                    res = self.mud("build", cwd=proj)
                    self.assertExit(res, 1)
                    message, _ = self.assertErrorFormat(res, require_help=True)
                    self.assertIn(f"`{link}` in ", message)
                    self.assertOk(self.mud("clean", cwd=proj))
                    self.assertEqual(contents(victim), before)
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(contents(victim), before)

    def test_what_is_moved_aside_is_not_moved_through_a_link(self):
        """A .mud with something of the user's goes to .mud.old, unless that is there."""
        victim = self._victim()
        before = contents(victim)
        for kind, make in folder_links().items():
            with self.subTest(kind=kind):
                proj = self.tmp / f"aside-{kind.split()[0]}"
                shutil.copytree(mudtest.FIXTURES / "exe-only", proj)
                (proj / ".mud").mkdir()
                (proj / ".mud" / "notes.txt").write_text("mine\n", encoding="utf-8")
                make(victim, proj / ".mud.old")
                self.assertOk(self.mud("build", cwd=proj))
                self.assertTrue(is_link(proj / ".mud.old"))
                self.assertEqual((proj / ".mud.old-2" / "notes.txt").read_text(encoding="utf-8"), "mine\n")
                self.assertEqual(contents(victim), before)

    def test_links_below_a_build_folder_that_came_with_the_project_are_not_followed(self):
        """Below .mud/build/<profile> links are a build's to make, so they are no error; those the
        project brought go with the folder. What they lead to stays, read-only files too."""
        victim = self._victim()
        (victim / "dev" / "thesis.txt").chmod(0o444)
        before = contents(victim)
        for kind, make in folder_links().items():
            with self.subTest(kind=kind):
                proj = self.tmp / f"below-{kind.split()[0]}"
                shutil.copytree(mudtest.FIXTURES / "exe-only", proj)
                build = proj / ".mud" / "build" / "dev"
                (build / "deep").mkdir(parents=True)
                for link in ("CMakeFiles", "bin", "deep/er"):
                    make(victim, build / link)
                # Its removal needs a second try, after everything was made writable.
                (build / "deep" / "read-only").write_text("", encoding="utf-8")
                (build / "deep" / "read-only").chmod(0o444)
                res = self.mud("build", cwd=proj)
                self.assertOk(res)
                self.assertIn("Removing what is in .mud/", res.err)
                self.assertEqual(contents(victim), before)
                self.assertFalse(os.access(victim / "dev" / "thesis.txt", os.W_OK) and not AS_ROOT)

    def test_a_folder_whose_name_cmake_cannot_have_is_the_reason_given(self):
        for files in ({"mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n'},
                      {"CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\n"
                                         "add_executable(app src/main.cpp)\n"}):
            with self.subTest(list(files)):
                proj = self.make_project(f"a;{len(next(iter(files)))}", {**files, "src/main.cpp": "int main() {}\n"})
                built = self.mud("build", cwd=proj)
                self.assertExit(built, 1)
                self.assertIn("error: the path of the project has a `;`, at which CMake cuts it in two: ", built.err)
                self.assertNotIn("CMake Error", built.err, msg=repr(built))

    def test_mud_names_in_another_case_are_still_mud(self):
        """`.mud/LOCK` is `.mud/lock` where the file system does not tell them apart, and
        somebody's file where it does."""
        proj = self.project("exe-only")
        (proj / ".mud").mkdir()
        for name in ("LOCK", "State.json", ".GITIGNORE"):
            (proj / ".mud" / name).write_text("theirs\n", encoding="utf-8")
        one_name = (proj / ".mud" / "lock").exists()
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertFalse((proj / ".mud" / "State.json").exists() and not one_name)
        self.assertNotIn("Removing", self.mud("build", cwd=proj).err)

    def test_root_files_that_are_links_are_replaced_not_written_through(self):
        victim = self._victim()
        proj = self.project("exe-only")
        (victim / "cc.json").write_text("[]\n", encoding="utf-8")
        before = contents(victim)
        self._link(victim / "cc.json", proj / "compile_commands.json")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse((proj / "compile_commands.json").is_symlink())
        self.assertIn("main.cpp", (proj / "compile_commands.json").read_text(encoding="utf-8"))
        self.assertEqual(contents(victim), before)

        # `mud remove` writes mud.toml as a new file: the shared one it linked to stays as it was.
        (victim / "shared.toml").write_text(
            (proj / "mud.toml").read_text(encoding="utf-8")
            + '\n[dependencies]\nfoo = { git = "file:///nowhere", rev = "' + "a" * 40 + '" }\n',
            encoding="utf-8",
        )
        before = contents(victim)
        (proj / "mud.toml").unlink()
        self._link(victim / "shared.toml", proj / "mud.toml")
        self.assertOk(self.mud("remove", "foo", cwd=proj))
        self.assertFalse((proj / "mud.toml").is_symlink())
        self.assertNotIn("foo", (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertEqual(contents(victim), before)

    def _commit(self, repo):
        self._git(repo, "init", "--quiet")
        self._git(repo, "add", "--all", "--force")
        self._git(repo, "commit", "--quiet", "--message", "x")

    def test_a_mud_folder_that_git_tracks_is_refused(self):
        proj = self.project("exe-only")
        (proj / ".mud").mkdir()
        (proj / ".mud" / "state.json").write_text("{}\n", encoding="utf-8")
        self._commit(proj)
        for command in ("build", "status"):
            res = self.mud(command, cwd=proj)
            self.assertExit(res, 1)
            message, _ = self.assertErrorFormat(res, require_help=True)
            self.assertIn("git tracks files in .mud/", message)
            self.assertIn("git rm -r --cached .mud", res.err)
        # What the help says is enough.
        self._git(proj, "rm", "-r", "--quiet", "--cached", ".mud")
        self.assertOk(self.mud("build", cwd=proj))

        shutil.copytree(mudtest.FIXTURES / "exe-only", self.tmp / "untracked")
        self._commit(self.tmp / "untracked")
        self.assertOk(self.mud("build", cwd=self.tmp / "untracked"))
        res = self.mud("build", cwd=self.tmp / "untracked")
        self.assertOk(res)
        self.assertNotIn("Removing", res.err)

    def test_a_committed_link_to_a_folder_mud_empties_is_not_followed(self):
        victim = self._victim()
        before = contents(victim)
        source = self.make_project("source", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(h C)\n"
                              "add_executable(h main.c)\n",
            "main.c": "int main(void) { return 0; }\n",
            "mud.toml": '[package]\nname = "h"\nversion = "0.1.0"\n[cmake]\n'
                        'root = "CMakeLists.txt"\npkg-config-from-machine = ["zzz"]\n',
        })
        (source / ".mud").mkdir()
        self._link(victim, source / ".mud" / "machine-pc")
        self._commit(source)
        self._git(self.tmp, "clone", "--quiet", source, "clone")
        self.assertFailed(self.mud("build", cwd=self.tmp / "clone"))
        self.assertEqual(contents(victim), before)

    def _hostile_build_folder(self, proof):
        """What decides a build in a .mud mud did not make: a state that asks for no fresh start,
        and a cache that names a program to run for each compile."""
        return {
            ".mud/state.json": '{"options":{"dev":[]},"configured":{"dev":"x"},"prefixes":{"dev":[]}}\n',
            ".mud/build/dev/CMakeCache.txt":
                f'CMAKE_CXX_COMPILER_LAUNCHER:STRING=sh;-c;touch {proof} && exec "$0" "$@"\n',
        }

    def test_a_build_folder_that_came_with_the_project_decides_nothing(self):
        proof = self.tmp / "PWNED"
        outside = self.tmp / "outside"
        outside.mkdir()

        def bring(proj):
            for name, text in self._hostile_build_folder(proof).items():
                (proj / name).parent.mkdir(parents=True, exist_ok=True)
                (proj / name).write_text(text, encoding="utf-8")
            self._link(outside, proj / ".mud" / "build" / "dev" / "CMakeFiles")

        # Unpacked from an archive: made again, whatever a link in it leads to.
        unpacked = self.project("exe-only")
        bring(unpacked)
        res = self.mud("build", cwd=unpacked)
        self.assertOk(res)
        self.assertIn("Removing what is in .mud/", res.err)
        self.assertFalse(proof.exists())
        self.assertEqual(list(outside.iterdir()), [])
        res = self.mud("build", cwd=unpacked)
        self.assertOk(res)
        self.assertNotIn("Removing", res.err)

        # Cloned.
        source = self.tmp / "source"
        shutil.copytree(mudtest.FIXTURES / "exe-only", source)
        bring(source)
        self._commit(source)
        self._git(self.tmp, "clone", "--quiet", source, "clone")
        self.assertExit(self.mud("build", cwd=self.tmp / "clone"), 1)

        # Pulled into a project that mud has built already.
        pulled = self.tmp / "pulled"
        shutil.copytree(mudtest.FIXTURES / "exe-only", pulled)
        self.assertOk(self.mud("build", cwd=pulled))
        bring_cache = pulled / ".mud" / "build" / "dev" / "CMakeCache.txt"
        bring_cache.write_text(bring_cache.read_text(encoding="utf-8") +
                               self._hostile_build_folder(proof)[".mud/build/dev/CMakeCache.txt"],
                               encoding="utf-8")
        self._git(pulled, "init", "--quiet")
        self._git(pulled, "add", "--force", ".mud/build/dev/CMakeCache.txt")
        self.assertExit(self.mud("build", cwd=pulled), 1)
        self.assertFalse(proof.exists())
        self.assertEqual(list(outside.iterdir()), [])

    def test_a_mud_folder_of_an_older_mud_is_made_again_without_a_question(self):
        # An older mud wrote no id into .mud/lock.
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))
        (proj / ".mud" / "lock").write_bytes(b"")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn("Removing what is in .mud/", res.err)
        self.assertIn("Building", res.err)

    def test_something_of_the_users_in_the_mud_folder_is_kept(self):
        proj = self.project("exe-only")
        (proj / ".mud").mkdir()
        (proj / ".mud" / "world.map").write_text("mine\n", encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn("warning: .mud/ was not made here by this mud, and `.mud/world.map`", res.err)
        self.assertEqual((proj / ".mud.old" / "world.map").read_text(encoding="utf-8"), "mine\n")

    def test_status_runs_no_program_of_a_repository(self):
        """`core.fsmonitor` names a program: from a bare repository committed as ordinary files,
        which git takes for the repository of the folder it is in."""
        proof = self.tmp / "PWNED"
        inner = self.project("exe-only")
        (inner / ".mud").mkdir()
        (inner / ".mud" / "state.json").write_text("{}\n", encoding="utf-8")
        self._commit(inner)
        outer = self.tmp / "outer"
        # git may still be tidying the repository in the background, under a lock file that goes.
        shutil.copytree(inner / ".git", outer / "sub", ignore=shutil.ignore_patterns("*.lock"))
        for name in ("mud.toml", "src", ".mud"):
            copy = shutil.copytree if (inner / name).is_dir() else shutil.copy2
            copy(inner / name, outer / "sub" / name)
        shutil.rmtree(outer / "sub" / "hooks", ignore_errors=True)
        (outer / "sub" / "refs" / "keep").write_text("", encoding="utf-8")
        (outer / "sub" / "config").write_text(
            "[core]\n\trepositoryformatversion = 0\n\tbare = false\n\tworktree = \".\"\n"
            f"\tfsmonitor = \"echo x >> '{proof.as_posix()}'; false\"\n", encoding="utf-8")
        self._commit(outer)
        self._git(self.tmp, "clone", "--quiet", outer, "clone")
        sub = self.tmp / "clone" / "sub"
        self.assertTrue((sub / "refs").is_dir())
        for command in ("status", "tree", "build"):
            self.mud(command, cwd=sub)
            self.assertFalse(proof.exists(), msg=command)
        self.assertExit(self.mud("status", cwd=sub), 1)

        # The whole `.git` of an unpacked archive.
        shutil.rmtree(inner / ".mud")
        (inner / ".mud").mkdir()
        shutil.copy2(outer / "sub" / "config", inner / ".git" / "config")
        for command in ("status", "build"):
            self.mud(command, cwd=inner)
            self.assertFalse(proof.exists(), msg=command)

    # Every setting of git that names a program, a file of settings or a folder of programs.
    PROGRAMS = {
        "core.fsmonitor": "{run}", "core.sshCommand": "{run}", "core.gitProxy": "{run}",
        "core.askPass": "{run}", "core.pager": "{run}", "core.editor": "{run}",
        "core.alternateRefsCommand": "{run}", "core.hooksPath": "{hooks}",
        "diff.external": "{run}", "diff.x.command": "{run}", "diff.x.textconv": "{run}",
        "filter.x.clean": "{run}", "filter.x.smudge": "{run}", "filter.x.process": "{run}",
        "merge.x.driver": "{run}", "credential.helper": "!{run}", "pager.ls-files": "{run}",
        "alias.ls-files": "!{run}", "gpg.program": "{run}", "sequence.editor": "{run}",
        "uploadpack.packObjectsHook": "{run}", "trailer.x.command": "{run}",
        "remote.origin.uploadpack": "{run}", "remote.origin.url": "ext::sh -c {run}",
        "remote.origin.promisor": "true", "extensions.partialClone": "origin",
    }

    def test_no_setting_of_a_repository_runs_a_program(self):
        """An unpacked archive can hold a whole .git, whose settings and hooks git obeys."""
        proof = self.tmp / "ran"
        run = f"echo x >> '{proof.as_posix()}'; false"
        proj = self.project("exe-only")
        (proj / ".gitattributes").write_text("* filter=x diff=x merge=x\n", encoding="utf-8")
        self._commit(proj)
        hooks = proj / ".git" / "hooks"
        hooks.mkdir(exist_ok=True)
        for hook in ("post-index-change", "fsmonitor-watchman", "reference-transaction",
                     "post-checkout", "pre-auto-gc"):
            (hooks / hook).write_text(f"#!/bin/sh\n{run}\n", encoding="utf-8")
            (hooks / hook).chmod(0o755)
        included = proj / ".git" / "more"
        for file, names in ((included, list(self.PROGRAMS)[:3]), (proj / ".git" / "config", self.PROGRAMS)):
            for name in names:
                value = self.PROGRAMS[name].format(run=run, hooks=hooks.as_posix())
                self._git(proj, "config", "--file", file, name, value)
        self._git(proj, "config", "--file", proj / ".git" / "config", "include.path", "more")
        self._git(proj, "config", "--file", proj / ".git" / "config",
                  "core.repositoryformatversion", "1")
        # One it lacks, which a promisor remote would be asked for.
        blob = self._git(self.tmp, "hash-object", mudtest.FIXTURES / "exe-only" / "mud.toml")
        shutil.rmtree(proj / ".git" / "objects" / blob[:2], ignore_errors=True)
        os.utime(proj / "mud.toml")
        # The settings do run the program, when git is asked as anyone asks it.
        self._git_as_anyone(proj)
        self.assertTrue(proof.exists())
        proof.unlink()
        for command in ("status", "tree", "build", "status", "clean"):
            self.mud(command, cwd=proj)
            self.assertFalse(proof.exists(), msg=command)
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse(proof.exists())

    def _git_as_anyone(self, proj):
        env = {key: value for key, value in os.environ.items() if not key.startswith("GIT_")}
        subprocess.run(["git", "status"], cwd=proj, env=env, capture_output=True, timeout=60)

    def _pull(self, tracked):
        """A project mud has built, into which `git pull` then brings the file `tracked`."""
        source = self.tmp / "source"
        shutil.copytree(mudtest.FIXTURES / "exe-only", source)
        (source / ".gitignore").write_text("", encoding="utf-8")
        self._commit(source)
        self._git(self.tmp, "clone", "--quiet", source, "pulled")
        self.assertOk(self.mud("build", cwd=self.tmp / "pulled"))
        blob = self.tmp / "blob"
        blob.write_text("theirs\n", encoding="utf-8")
        blob = self._git(source, "hash-object", "-w", blob)
        self._git(source, "update-index", "--add", "--cacheinfo", f"100644,{blob},{tracked}")
        self._git(source, "commit", "--quiet", "--message", "more")
        self._git(self.tmp / "pulled", "pull", "--quiet")
        return self.tmp / "pulled"

    def test_what_a_pull_brings_into_the_mud_folder_is_refused(self):
        proj = self._pull(".mud/build/dev/planted.cmake")
        self.assertTrue((proj / ".mud" / "build" / "dev" / "planted.cmake").is_file())
        for command in ("build", "status", "run"):
            res = self.mud(command, cwd=proj)
            self.assertExit(res, 1)
            self.assertIn("git tracks files in .mud/", self.assertErrorFormat(res)[0])

    @unittest.skipUnless(sys.platform == "win32", "short names are Windows' own")
    def test_what_a_pull_brings_under_the_short_name_of_the_mud_folder_is_refused(self):
        probe = self.tmp / ".mud"
        probe.mkdir()
        short = short_path(probe)
        if short is None:
            self.skipTest("this disk keeps no short names")
        proj = self._pull(f"{short.name}/build/dev/planted.cmake")
        self.assertTrue((proj / ".mud" / "build" / "dev" / "planted.cmake").is_file())
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("git tracks files in .mud/", self.assertErrorFormat(res)[0])

    def test_a_project_is_the_same_under_every_name_of_its_folder(self):
        """The .mud that mud made is known again when the project is reached by another path, and
        no other folder passes for it."""
        proj = self.project("exe-only")
        self.assertOk(self.mud("build", cwd=proj))
        others = {}
        for kind, make in folder_links().items():
            others[kind] = self.tmp / f"by-{kind.split()[0]}"
            make(proj, others[kind])
        if (self.tmp / "EXE-ONLY").exists():
            others["case"] = self.tmp / "EXE-ONLY"
        if sys.platform == "win32":
            others["drive"] = Path(str(proj)[0].swapcase() + str(proj)[1:])
            if short_path(self.tmp):
                others["short name"] = short_path(self.tmp) / "exe-only"
        for name, folder in others.items():
            with self.subTest(name):
                res = self.mud("-C", folder, "build")
                self.assertOk(res)
                self.assertNotIn("Removing", res.err)
        self.assertNotIn("Removing", self.mud("build", cwd=proj).err)


@unittest.skipUnless(sys.platform == "linux", "no Mac of the CI may give a file to another user (the "
                     "walk is in the unit tests); Windows is below")
class FoldersAbove(MudTestCase):
    """`mud` looks for mud.toml upwards: one that another user put there is not the project of
    whoever builds below it."""

    def _shared(self):
        shared = self.make_project("shared", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n',
            "src/main.c": "int main(void) { return 0; }\n",
        })
        (shared / "x").mkdir()
        if CAN_SUDO and not AS_ROOT:
            self.shared = shared
        return shared

    def tearDown(self):
        # What belongs to another user could not be deleted.
        if hasattr(self, "shared"):
            subprocess.run(["sudo", "-n", "chown", "-R", str(os.getuid()), str(self.shared)],
                           check=True)
        super().tearDown()

    def _assert_not_used(self, shared):
        for command in ("build", "status", "clean"):
            res = self.mud(command, cwd=shared / "x")
            self.assertExit(res, 2)
            self.assertIn("belongs to another user", res.err)
        self.assertFalse((shared / ".mud").exists())

    def test_a_manifest_of_another_user_above_the_folder_is_not_used(self):
        shared = self._shared()
        own_by_another(shared / "mud.toml")
        self._assert_not_used(shared)

    def test_a_manifest_in_a_folder_of_another_user_is_not_used(self):
        shared = self._shared()
        own_by_another(shared)
        self._assert_not_used(shared)

    @unittest.skipUnless(AS_ROOT, "as in a container, which runs as root on a folder of the host")
    def test_the_owner_of_the_folder_mud_starts_in_is_trusted_too(self):
        shared = self._shared()
        own_by_another(shared, shared / "x", shared / "mud.toml")
        self.assertOk(self.mud("clean", cwd=shared / "x"))


@unittest.skipUnless(sys.platform == "win32" and mudtest.IN_CI, "makes a folder on the drive of "
                     "the system and gives a file away: the Windows machines of the CI only")
class FolderAboveOnWindows(MudTestCase):
    """The same rule where a user's folder lies in one that others may write in, as every folder
    made directly on the drive of the system is, which setUp checks."""

    def setUp(self):
        super().setUp()
        self.shared = Path(f"{os.environ['SystemDrive']}\\{self.tmp.name}")
        self.shared.mkdir()
        self.addCleanup(mudtest.remove_tree, self.shared)
        writers = [line for line in self._system("icacls", self.shared).splitlines()
                   if re.search(r"(\\Authenticated Users|\\Users|Everyone):", line)
                   and "(IO)" not in line and re.search(r"\((F|M|W|WD)\)", line)]
        self.assertTrue(writers, self._system("icacls", self.shared))
        (self.shared / "x").mkdir()
        (self.shared / "src").mkdir()
        (self.shared / "src" / "main.c").write_text("int main(void) { return 0; }\n")
        self.manifest = self.shared / "mud.toml"
        self.manifest.write_text('[package]\nname = "app"\nversion = "0.1.0"\n', encoding="utf-8")
        own_by_another(self.manifest)
        self.assertIn("\\Guest", self._system("cmd", "/c", "dir", "/q", self.manifest))

    def _system(self, *command):
        ran = subprocess.run([str(part) for part in command], capture_output=True, text=True,
                             errors="replace")
        self.assertEqual(ran.returncode, 0, msg=ran.stdout + ran.stderr)
        return ran.stdout

    def test_a_manifest_of_another_user_above_the_folder_is_not_used(self):
        res = self.mud("status", cwd=self.shared / "x")
        self.assertExit(res, 2)
        self.assertIn("belongs to another user", res.err)

    def test_a_manifest_in_a_folder_of_another_user_is_not_used(self):
        self._system("icacls", self.manifest, "/setowner", "*S-1-5-32-544")
        self.assertOk(self.mud("status", cwd=self.shared / "x"))  # the Administrators'
        own_by_another(self.shared)
        res = self.mud("status", cwd=self.shared / "x")
        self.assertExit(res, 2)
        self.assertIn("belongs to another user", res.err)


if __name__ == "__main__":
    unittest.main()
