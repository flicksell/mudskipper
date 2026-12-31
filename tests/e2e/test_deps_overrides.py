"""End-to-end tests for [overrides] (manifest.md, "Overrides"): an entry that settles a package
of the graph wherever it appears, without making it a dependency."""

import mudtest
from mudtest import MudTestCase


def manifest(rest):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n{rest}'


def index_entry(name, version, *, git, tag, rev):
    return {"name": name, "version": version, "git": git, "tag": tag, "rev": rev}


MID_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_mid.hpp"\n'
    'int main() { std::printf("mid=%d\\n", basic_mid_value()); return 0; }\n'
)

DEPENDS_ON_MID = '\n[dependencies]\nbasic-mid = "1.0"\n'


def warnings(completed):
    return [line for line in completed.err.splitlines() if line.startswith("warning: ")]


class OverridesTest(MudTestCase):
    """A depends on B through the index; the project depends on A only."""

    def setUp(self):
        super().setUp()
        self.leaf_url, self.leaf_rev = self.lib_repo("basic-leaf", tag="v1", branch="main")
        self.mid_url, self.mid_rev = self.lib_repo("basic-mid", tag="v1", branch="main")
        self.dev_url, self.dev_rev = self.lib_repo("basic-dev", tag="v1", branch="main")
        self.use_index()

    def use_index(self):
        self.registry(
            {
                "basic-leaf": index_entry(
                    "basic-leaf", "1.0.0", git=self.leaf_url, tag="v1", rev=self.leaf_rev
                ),
                "basic-mid": index_entry(
                    "basic-mid", "1.0.0", git=self.mid_url, tag="v1", rev=self.mid_rev
                ),
                "basic-dev": index_entry(
                    "basic-dev", "1.0.0", git=self.dev_url, tag="v1", rev=self.dev_rev
                ),
            }
        )

    def fork_leaf(self, value):
        """A clone of basic-leaf under another URL whose value is `value`. Returns its URL and
        its commit."""
        libs = self.tmp / "libs"
        self._git(libs, "clone", "--quiet", libs / "basic-leaf", "leaf-fork")
        self._git(libs / "leaf-fork", "config", "uploadpack.allowAnySHA1InWant", "true")
        commit = self.lib_commit(
            "leaf-fork",
            {
                "src/basic_leaf.cpp": '#include "basic_leaf.hpp"\n'
                f"int basic_leaf_value() {{ return {value}; }}\n"
            },
        )
        return (libs / "leaf-fork").as_uri(), commit

    def project_with(self, rest):
        return self.make_project("app", {"mud.toml": manifest(rest), "src/main.cpp": MID_MAIN})

    def write_manifest(self, proj, rest):
        (proj / "mud.toml").write_text(manifest(rest), encoding="utf-8")

    def lock(self, proj):
        return (proj / "mud.lock").read_text(encoding="utf-8")

    def test_a_fork_replaces_the_indirect_package_and_removing_it_goes_back(self):
        proj = self.project_with(DEPENDS_ON_MID)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=142\n")
        [index_mid] = self.entries("basic-mid")

        fork_url, fork_rev = self.fork_leaf(7)
        overridden = (
            DEPENDS_ON_MID
            + f'\n[overrides]\nbasic-leaf = {{ git = "{fork_url}", rev = "{fork_rev}" }}\n'
        )
        self.write_manifest(proj, overridden)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=107\n", msg=repr(res))
        self.assertEqual(warnings(res), [], msg=repr(res))
        lock = self.lock(proj)
        self.assertIn(
            '[[package]]\nname = "basic-leaf"\n'
            f'source = "git+{fork_url}?rev={fork_rev}#{fork_rev}"\n',
            lock,
        )
        # basic-mid is rebuilt against the fork; the entry built against the index's is kept.
        mids = self.entries("basic-mid")
        self.assertEqual(len(mids), 2)
        self.assertIn(index_mid.path, [entry.path for entry in mids])

        # The overridden package is still only an indirect one.
        removed = self.mud("remove", "basic-leaf", cwd=proj)
        self.assertExit(removed, 2)
        self.assertIn("error: `basic-leaf` is not a dependency", removed.err)
        self.assertIn("it is in [overrides]", removed.err)
        added = self.mud("add", "basic-leaf", cwd=proj)
        self.assertExit(added, 2)
        self.assertIn("error: `basic-leaf` is in [overrides]", added.err)
        self.assertEqual((proj / "mud.toml").read_text(encoding="utf-8"), manifest(overridden))

        # `update` keeps the fork: a library still needs it, and nothing about it is new.
        before = self.lock(proj)
        updated = self.mud("update", "basic-leaf", cwd=proj)
        self.assertOk(updated)
        self.assertEqual(updated.err, "    Updating nothing: mud.lock is up to date\n")
        self.assertEqual(self.lock(proj), before)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=107\n", msg=repr(res))
        self.assertIn(f"git+{fork_url}?rev={fork_rev}#{fork_rev}", self.lock(proj))

        # Without the override the index's package is used again, from the entries already built.
        self.write_manifest(proj, DEPENDS_ON_MID)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=142\n", msg=repr(res))
        lock = self.lock(proj)
        self.assertIn(
            '[[package]]\nname = "basic-leaf"\nversion = "1.0.0"\n'
            f'source = "git+{self.leaf_url}?tag=v1#{self.leaf_rev}"\n',
            lock,
        )
        self.assertEqual(len(self.entries("basic-mid")), 2)

    def test_options_only_rebuild_the_package_and_its_dependents_under_new_keys(self):
        # basic-leaf with an option that changes its value.
        repo = self.tmp / "libs" / "basic-leaf"
        cmake = (repo / "CMakeLists.txt").read_text(encoding="utf-8")
        cmake = cmake.replace(
            "add_library(basic-leaf src/basic_leaf.cpp)\n",
            "add_library(basic-leaf src/basic_leaf.cpp)\n"
            'option(LEAF_BIG "" OFF)\n'
            "if(LEAF_BIG)\n  target_compile_definitions(basic-leaf PRIVATE LEAF_BIG)\nendif()\n",
        )
        self.leaf_rev = self.lib_commit(
            "basic-leaf",
            {
                "CMakeLists.txt": cmake,
                "src/basic_leaf.cpp": '#include "basic_leaf.hpp"\n'
                "#ifdef LEAF_BIG\nint basic_leaf_value() { return 4200; }\n"
                "#else\nint basic_leaf_value() { return 42; }\n#endif\n",
            },
        )
        self._git(repo, "tag", "--force", "v1")
        self.use_index()

        proj = self.project_with(DEPENDS_ON_MID)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=142\n")
        [old_leaf] = self.entries("basic-leaf")
        [old_mid] = self.entries("basic-mid")
        lock_before = self.lock(proj)

        self.write_manifest(
            proj, DEPENDS_ON_MID + "\n[overrides]\nbasic-leaf = { options = { LEAF_BIG = true } }\n"
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=4300\n", msg=repr(res))
        # Settings are not locked: the pins stay as they were.
        self.assertEqual(self.lock(proj), lock_before)

        leaves = self.entries("basic-leaf")
        mids = self.entries("basic-mid")
        self.assertEqual(len(leaves), 2)
        self.assertEqual(len(mids), 2)
        [new_leaf] = [entry for entry in leaves if entry.path != old_leaf.path]
        [new_mid] = [entry for entry in mids if entry.path != old_mid.path]
        self.assertNotEqual(new_leaf.meta["key"], old_leaf.meta["key"])
        self.assertNotEqual(new_mid.meta["key"], old_mid.meta["key"])
        # The old entries are left as they were.
        self.assertEqual([e.meta for e in leaves if e.path == old_leaf.path], [old_leaf.meta])
        self.assertEqual([e.meta for e in mids if e.path == old_mid.path], [old_mid.meta])

    def test_an_override_nothing_uses_is_a_warning_and_is_not_fetched(self):
        proj = self.project_with(DEPENDS_ON_MID + '\n[overrides]\nbasic-dev = "1.0"\n')
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertEqual(
            warnings(res),
            ["warning: `basic-dev` is in [overrides], but nothing in the dependency graph uses it"],
        )
        self.assertNotIn("basic-dev", self.lock(proj))
        self.assertEqual(self.entries("basic-dev"), [])
        self.assertFalse(any(path.name.startswith("basic-dev") for path in self.home.rglob("*")))

        # The same with no dependencies at all.
        bare = self.make_project(
            "bare",
            {
                "mud.toml": manifest('\n[overrides]\nbasic-dev = "1.0"\n'),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=bare)
        self.assertOk(res)
        self.assertEqual(
            warnings(res),
            ["warning: `basic-dev` is in [overrides], but nothing in the dependency graph uses it"],
        )
        self.assertFalse((bare / "mud.lock").exists())

    def test_a_name_in_overrides_and_dependencies_is_an_error(self):
        proj = self.project_with(DEPENDS_ON_MID + '\n[overrides]\nbasic-mid = "1.0"\n')
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertTrue(message.startswith("error: "), msg=message)
        self.assertTrue(
            message.endswith("mud.toml:10: `basic-mid` is in both [overrides] and [dependencies]"),
            msg=message,
        )
        self.assertEqual(
            help_line,
            "  help: put its settings on the dependency itself and remove it from [overrides]",
        )
        self.assertFalse((proj / "mud.lock").exists())
        self.assertEqual(self.entries("basic-mid"), [])
