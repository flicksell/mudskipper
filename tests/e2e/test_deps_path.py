"""End-to-end tests: dependencies on a folder (manifest.md, "path"; store.md, "Path sources")."""

import os
import shutil
from pathlib import Path

from mudtest import FIXTURES, MudTestCase


def manifest(deps, name="app", table="dependencies"):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 20\n\n[{table}]\n{deps}\n'


APP_MAIN = (
    "#include <cstdio>\n"
    '#include "greet/greet.hpp"\n'
    'int main() { std::printf("greet=%d\\n", greet::value()); return 0; }\n'
)


def greet_source(offset):
    return (
        '#include "greet/greet.hpp"\n#include "basic_leaf.hpp"\n'
        f"int greet::value() {{ return basic_leaf_value() + {offset}; }}\n"
    )


GREET = {
    "mud.toml": '[package]\nname = "greet"\nversion = "1.0.0"\n\n[dependencies]\nbasic-leaf = "1.0"\n',
    "include/greet/greet.hpp": "#pragma once\nnamespace greet { int value(); }\n",
    "src/greet.cpp": greet_source(1000),
}

MID_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_mid.hpp"\n'
    'int main() { std::printf("mid=%d\\n", basic_mid_value()); return 0; }\n'
)


def warnings(completed):
    return [line for line in completed.err.splitlines() if line.startswith("warning: ")]


def touch_later(path):
    """Moves a file's modification time on, as an editor saving it a moment later would."""
    stat = path.stat()
    os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns + 2_000_000_000))


class PathDependency(MudTestCase):
    def setUp(self):
        super().setUp()
        self.leaf_url, self.leaf_rev = self.lib_repo("basic-leaf")
        self.mid_url, self.mid_rev = self.lib_repo("basic-mid")
        self.registry(
            {
                "basic-leaf": {"version": "1.0.0", "git": self.leaf_url, "tag": "v1", "rev": self.leaf_rev},
                "basic-mid": {"version": "1.0.0", "git": self.mid_url, "tag": "v1", "rev": self.mid_rev},
            }
        )

    def test_a_mud_library_by_path_is_rebuilt_when_its_source_changes(self):
        greet = self.make_project("greet", GREET)
        proj = self.make_project(
            "app", {"mud.toml": manifest('greet = { path = "../greet" }'), "src/main.cpp": APP_MAIN}
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=1042\n")
        self.assertIn("Building greet (../greet)", run.err)
        self.assertNotIn("Fetching greet", run.err)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('[[package]]\nname = "greet"\nsource = "path+../greet"\n', lock)
        self.assertIn('name = "basic-leaf"\nversion = "1.0.0"\n', lock)
        # Outside the project, which is in no repository: the lockfile does not reproduce it.
        self.assertEqual(
            warnings(run),
            [
                "warning: `greet` is the folder ../greet, outside this project's repository: "
                "mud.lock records only its path, so it does not make the build reproducible "
                "elsewhere"
            ],
        )
        # Nothing is written into the folder, and nothing of it is copied into the store.
        self.assertEqual(sorted(p.name for p in greet.iterdir()), ["include", "mud.toml", "src"])
        self.assertEqual(list((self.home / "src").glob("greet-*")), [])

        # Unchanged: nothing to do, not even the dependency step.
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Building greet", again.err)
        self.assertEqual(warnings(again), [])

        # An edit of the library rebuilds it and the program.
        source = greet / "src" / "greet.cpp"
        source.write_text(greet_source(2000), encoding="utf-8")
        touch_later(source)
        edited = self.mud("run", cwd=proj)
        self.assertOk(edited)
        self.assertEqual(edited.out, "greet=2042\n")
        self.assertIn("Building greet (../greet)", edited.err)
        self.assertEqual(len(self.entries("greet")), 2)
        self.assertEqual(len(self.entries("basic-leaf")), 1)

        # A second project on the same folder shares its build.
        other = self.make_project(
            "other",
            {"mud.toml": manifest('greet = { path = "../greet" }', name="other"), "src/main.cpp": APP_MAIN},
        )
        shared = self.mud("run", cwd=other)
        self.assertOk(shared)
        self.assertEqual(shared.out, "greet=2042\n")
        self.assertNotIn("Building greet", shared.err)

    def test_a_folder_that_is_a_link_is_the_folder_it_leads_to(self):
        greet = self.make_project("greet", GREET)
        proj = self.make_project(
            "work/app", {"mud.toml": manifest('greet = { path = "../greet" }'), "src/main.cpp": APP_MAIN}
        )
        self._git(self.tmp / "work", "init", "--quiet")
        try:
            os.symlink(greet, self.tmp / "work" / "greet", target_is_directory=True)
        except OSError as error:  # Windows without the right to make links
            self.skipTest(f"cannot make a symbolic link: {error}")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=1042\n")
        # The link is in the repository, the folder it leads to is not: that is what is built.
        self.assertEqual(len(warnings(run)), 1, msg=repr(run))
        self.assertIn("`greet` is the folder ../greet, outside", run.err)
        self.assertIn('source = "path+../greet"', (proj / "mud.lock").read_text())
        # Nothing is written through the link.
        self.assertEqual(sorted(p.name for p in greet.iterdir()), ["include", "mud.toml", "src"])

        # An edit in the folder it leads to is noticed.
        source = greet / "src" / "greet.cpp"
        source.write_text(greet_source(3000), encoding="utf-8")
        touch_later(source)
        edited = self.mud("run", cwd=proj)
        self.assertOk(edited)
        self.assertEqual(edited.out, "greet=3042\n")

        # The folder by its own name is the same source: one store entry for both.
        direct = self.make_project(
            "direct", {"mud.toml": manifest('greet = { path = "../greet" }', name="direct"), "src/main.cpp": APP_MAIN}
        )
        shared = self.mud("run", cwd=direct)
        self.assertOk(shared)
        self.assertEqual(shared.out, "greet=3042\n")
        self.assertNotIn("Building greet", shared.err)

    def test_a_path_override_of_an_indirect_dependency(self):
        local = self.tmp / "work" / "leaf"
        shutil.copytree(FIXTURES / "libs" / "basic-leaf", local)
        (local / "src" / "basic_leaf.cpp").write_text(
            '#include "basic_leaf.hpp"\nint basic_leaf_value() { return 7; }\n', encoding="utf-8"
        )
        proj = self.make_project(
            "work/app",
            {
                "mud.toml": manifest('basic-mid = "1.0"')
                + '\n[overrides]\nbasic-leaf = { path = "../leaf" }\n',
                "src/main.cpp": MID_MAIN,
            },
        )
        # Inside the repository the project is in: no warning.
        self._git(self.tmp / "work", "init", "--quiet")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "mid=107\n")
        self.assertEqual(warnings(run), [])
        self.assertIn('name = "basic-leaf"\nsource = "path+../leaf"\n', (proj / "mud.lock").read_text())

        source = local / "src" / "basic_leaf.cpp"
        source.write_text('#include "basic_leaf.hpp"\nint basic_leaf_value() { return 8; }\n')
        touch_later(source)
        edited = self.mud("run", cwd=proj)
        self.assertOk(edited)
        self.assertEqual(edited.out, "mid=108\n")
        # The library built against it is rebuilt too.
        self.assertIn("Building basic-mid", edited.err)

    def test_a_path_library_with_a_path_dependency_of_its_own(self):
        self.make_project(
            "libs/leafy",
            {
                "mud.toml": '[package]\nname = "leafy"\nversion = "1.0.0"\n',
                "include/leafy.hpp": "#pragma once\ninline int leafy() { return 5; }\n",
            },
        )
        files = dict(GREET)
        files["mud.toml"] = (
            '[package]\nname = "greet"\nversion = "1.0.0"\n\n[dependencies]\n'
            'basic-leaf = "1.0"\nleafy = { path = "../leafy" }\n'
        )
        files["src/greet.cpp"] = (
            '#include "greet/greet.hpp"\n#include "basic_leaf.hpp"\n#include "leafy.hpp"\n'
            "int greet::value() { return basic_leaf_value() + leafy() * 1000; }\n"
        )
        self.make_project("libs/greet", files)
        proj = self.make_project(
            "app", {"mud.toml": manifest('greet = { path = "../libs/greet" }'), "src/main.cpp": APP_MAIN}
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=5042\n")
        # Relative to the project in its lockfile, as the library's path was relative to it.
        self.assertIn('name = "leafy"\nsource = "path+../libs/leafy"\n', (proj / "mud.lock").read_text())

    def test_a_git_library_cannot_depend_on_a_folder(self):
        repo = self.make_project(
            "libs/greet",
            {
                "mud.toml": '[package]\nname = "greet"\nversion = "1.0.0"\n\n[dependencies]\n'
                'near = { path = "../near" }\n',
                "include/greet/greet.hpp": "#pragma once\n",
            },
        )
        self._git(repo, "init", "--quiet")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "greet")
        rev = self._git(repo, "rev-parse", "HEAD")
        proj = self.make_project(
            "app",
            {
                "mud.toml": manifest(f'greet = {{ git = "{repo.as_uri()}", rev = "{rev}" }}'),
                "src/main.cpp": "int main() {}\n",
            },
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`greet` depends on `near` by path", err)
        self.assertIn("[overrides]", help_line)

    def test_add_with_a_path(self):
        self.make_project("greet", GREET)
        proj = self.make_project("app", {"mud.toml": manifest(""), "src/main.cpp": APP_MAIN})
        (proj / "src" / "sub").mkdir()
        # Relative to the folder it is run in, written relative to the project.
        added = self.mud("add", "greet", "--path", "../../greet", cwd=proj / "src")
        self.assertOk(added)
        self.assertIn("Adding greet (../greet) to dependencies", added.err)
        self.assertIn('greet = { path = "../greet" }', (proj / "mud.toml").read_text())
        self.assertIn('source = "path+../greet"', (proj / "mud.lock").read_text())
        self.assertEqual(len(warnings(added)), 1, msg=repr(added))
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=1042\n")

        missing = self.mud("add", "nothing", "--path", "../nothing", cwd=proj)
        self.assertExit(missing, 2)
        err, _ = self.assertErrorFormat(missing)
        self.assertIn("which is not a folder", err)
        self.assertNotIn("nothing", (proj / "mud.toml").read_text())

    def test_a_folder_that_does_not_exist(self):
        proj = self.make_project(
            "app", {"mud.toml": manifest('gone = { path = "../gone" }'), "src/main.cpp": "int main() {}\n"}
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`gone`: the folder ../gone", err)
        self.assertIn("does not exist", err)
        self.assertIn("relative to the folder of the mud.toml", help_line)
        self.assertEqual(warnings(failed), [])


del Path
