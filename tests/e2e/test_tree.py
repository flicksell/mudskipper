"""End-to-end tests for `mud tree` (cli.md, `mud tree`)."""

from mudtest import MudTestCase


class TreeTest(MudTestCase):
    def _project(self, overrides=""):
        leaf_url, leaf_rev = self.lib_repo("basic-leaf", tag="v1")
        mid_url, mid_rev = self.lib_repo("basic-mid", tag="v1")
        cpp_url, cpp_rev = self.lib_repo("basic-cpp", tag="v1")
        self.registry(
            {
                "basic-leaf": {"version": "1.0.0", "git": leaf_url, "tag": "v1", "rev": leaf_rev},
                "basic-mid": {"version": "1.0.0", "git": mid_url, "tag": "v1", "rev": mid_rev},
            }
        )
        manifest = (
            '[package]\nname = "app"\nversion = "0.1.0"\n\n'
            '[dependencies]\nbasic-mid = "1.0"\n\n'
            f'[dev-dependencies]\nbasic-cpp = {{ git = "{cpp_url}", tag = "v1" }}\n'
            + overrides
        )
        return self.make_project(
            "app",
            {
                "mud.toml": manifest,
                "src/main.cpp": '#include "basic_mid.hpp"\nint main() { return 0; }\n',
            },
        ), cpp_rev

    def test_before_the_first_build_only_the_direct_dependencies_are_known(self):
        proj, _ = self._project()
        res = self.mud("tree", cwd=proj)
        self.assertOk(res)
        self.assertEqual(
            res.out,
            "app v0.1.0\n"
            "  basic-mid (not built)\n"
            "[dev-dependencies]\n"
            "  basic-cpp (not built)\n",
        )
        self.assertIn("warning: nothing has been built yet", res.err)
        self.assertIn("mud build", res.err)
        # It built nothing, and fetched nothing.
        self.assertEqual(self.entries("basic-mid"), [])
        self.assertFalse((self.home / "src").exists())

    def test_after_a_build_the_whole_graph_with_versions_commits_and_marks(self):
        proj, cpp_rev = self._project(
            '\n[overrides]\nbasic-leaf = { options = { LEAF_UNUSED = true } }\n'
        )
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("tree", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.err, "")
        self.assertEqual(
            res.out,
            "app v0.1.0\n"
            "  basic-mid 1.0.0\n"
            "    basic-leaf 1.0.0 (override)\n"
            "[dev-dependencies]\n"
            f"  basic-cpp {cpp_rev[:10]}\n",
        )
        why = self.mud("tree", "--why", "basic-leaf", cwd=proj)
        self.assertOk(why)
        self.assertEqual(
            why.out, "app v0.1.0 -> basic-mid 1.0.0 -> basic-leaf 1.0.0 (override)\n"
        )
        dev = self.mud("tree", "--why", "basic-cpp", cwd=proj)
        self.assertEqual(dev.out, f"app v0.1.0 [dev-dependencies] -> basic-cpp {cpp_rev[:10]}\n")

        missing = self.mud("tree", "--why", "zlib", cwd=proj)
        self.assertExit(missing, 2)
        self.assertErrorFormat(missing)
        self.assertEqual(missing.out, "")

    def test_a_package_of_a_fetchcontent_declaration_is_marked(self):
        url, rev = self.lib_repo("basic-leaf", tag="v1")
        proj = self.make_project(
            "decl",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.24)\n"
                    "project(decl LANGUAGES CXX)\n"
                    "include(FetchContent)\n"
                    f"FetchContent_Declare(basic-leaf GIT_REPOSITORY {url} GIT_TAG v1)\n"
                    "FetchContent_MakeAvailable(basic-leaf)\n"
                    "add_executable(app main.cpp)\n"
                    "target_link_libraries(app PRIVATE basic-leaf::basic-leaf)\n"
                ),
                "main.cpp": "int main() { return 0; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("tree", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, f"decl\n  basic-leaf {rev[:10]} (FetchContent)\n")

    def test_tree_needs_a_project(self):
        res = self.mud("tree", cwd=self.tmp)
        self.assertExit(res, 2)
        self.assertErrorFormat(res, require_help=True)

    def test_far_more_paths_than_are_printed(self):
        """Layers of two members that each use both of the next one: every layer doubles the
        paths, so that they can be counted but not listed."""
        layers = 40
        files = {"mud.toml": '[workspace]\nmembers = ["*"]\n'}
        for layer in range(1, layers + 1):
            for side in "ab":
                name = f"{side}{layer}"
                uses = "".join(
                    f'{other}{layer + 1} = {{ path = "../{other}{layer + 1}" }}\n'
                    for other in ("ab" if layer < layers else "")
                )
                files[f"{name}/mud.toml"] = (
                    f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n{uses}'
                )
                files[f"{name}/src/{name}.cpp"] = f"int {name}() {{ return 0; }}\n"
        root = self.make_project("layers", files)
        res = self.mud("tree", "--why", f"a{layers}", cwd=root / "a1")
        self.assertOk(res)
        lines = res.out.splitlines()
        self.assertEqual(len(lines), 101)
        self.assertEqual(len(set(lines)), 101)
        self.assertTrue(lines[0].startswith("a1 v0.1.0 -> a2 v0.1.0 (member) -> "), msg=lines[0])
        self.assertEqual(lines[-1], f"... and {2 ** (layers - 2) - 100} more paths")
