"""An index entry built on some systems only (docs/contracts/index.md, "Systems")."""

import sys

from mudtest import MudTestCase

HOST = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
OTHER = "windows" if HOST != "windows" else "linux"
WRAPPED = '\n[cmake]\nroot = "CMakeLists.txt"\n'


class Systems(MudTestCase):
    def elsewhere(self, lib="alpha", **extra):
        url, rev = self.lib_repo(lib)
        return {"version": "1.0.0", "git": url, "rev": rev, "systems": [OTHER], **extra}

    def wrapped(self, fixture):
        proj = self.project(fixture)
        (proj / "mud.toml").write_text(
            f'[package]\nname = "{proj.name}"\nversion = "0.1.0"\n'
            + WRAPPED
            + '\n[dependencies]\nalpha = "1"\n',
            encoding="utf-8",
        )
        return proj

    def test_a_dependency_built_elsewhere_is_left_out_and_still_pinned(self):
        self.registry({"alpha": self.elsewhere()})
        proj = self.make_project(
            "names-alpha",
            {
                "mud.toml": '[package]\nname = "names-alpha"\nversion = "0.1.0"\n'
                '\n[dependencies]\nalpha = "1"\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn(f"Skipping `alpha`, which the index builds on {OTHER} only", res.err, msg=repr(res))
        self.assertEqual(self.entries("alpha"), [])
        # The lockfile is the same on every system.
        self.assertIn('name = "alpha"', (proj / "mud.lock").read_text(encoding="utf-8"))
        # Said by the commands that show what the project has, and no build is asked for.
        status = self.mud("status", cwd=proj)
        self.assertOk(status)
        self.assertRegex(
            status.out, rf"alpha +not built here: the index builds it on {OTHER} only\n"
        )
        tree = self.mud("tree", cwd=proj)
        self.assertOk(tree)
        self.assertEqual(tree.err, "", msg=repr(tree))
        self.assertEqual(tree.out, f"names-alpha v0.1.0\n  alpha 1.0.0 ({OTHER} only)\n")

    def test_an_optional_lookup_is_not_found(self):
        self.registry({"alpha": self.elsewhere()})
        proj = self.wrapped("wrapped/optional-find")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "without alpha\n", msg=repr(res))

    def test_a_required_lookup_says_where_it_is_built(self):
        self.registry({"alpha": self.elsewhere()})
        proj = self.wrapped("wrapped/find-package")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn(
            f"error: `find-package` requires `alpha`, and the index builds `alpha` on {OTHER} only",
            res.err,
            msg=repr(res),
        )

    def test_a_library_that_requires_it_says_where_it_is_built(self):
        mid_url, mid_rev = self.lib_repo("basic-mid")
        self.registry(
            {
                "basic-leaf": self.elsewhere("basic-leaf"),
                "basic-mid": {"version": "1.0.0", "git": mid_url, "rev": mid_rev},
            }
        )
        proj = self.make_project(
            "needs-mid",
            {
                "mud.toml": '[package]\nname = "needs-mid"\nversion = "0.1.0"\n'
                '\n[dependencies]\nbasic-mid = "1"\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn(
            "error: `basic-mid` requires `basic-leaf`, and the index builds `basic-leaf` on "
            f"{OTHER} only",
            res.err,
            msg=repr(res),
        )
        self.assertEqual(self.entries("basic-leaf"), [])

    def test_a_mud_library_that_names_it_is_built_without_it(self):
        # As in the library's own project: a manifest has no dependencies by system.
        self.registry({"alpha": self.elsewhere()})
        self.make_project(
            "greet",
            {
                "mud.toml": '[package]\nname = "greet"\nversion = "0.1.0"\n'
                '\n[dependencies]\nalpha = "1"\n',
                "include/greet.hpp": "#pragma once\nint greet();\n",
                "src/greet.cpp": '#include "greet.hpp"\nint greet() { return 7; }\n',
            },
        )
        proj = self.make_project(
            "uses-greet",
            {
                "mud.toml": '[package]\nname = "uses-greet"\nversion = "0.1.0"\n'
                '\n[dependencies]\ngreet = { path = "../greet" }\n',
                "src/main.cpp": '#include <cstdio>\n#include "greet.hpp"\n'
                'int main() { std::printf("%d\\n", greet()); }\n',
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "7\n", msg=repr(res))
        self.assertIn(
            f"Skipping `alpha` (for greet), which the index builds on {OTHER} only", res.err
        )
        self.assertEqual(self.entries("alpha"), [])
        self.assertIn('name = "alpha"', (proj / "mud.lock").read_text(encoding="utf-8"))

    def test_a_system_table_can_build_with_cmake_where_the_others_use_a_recipe(self):
        # hwloc: autotools on two systems, its CMake build on Windows.
        url, rev = self.lib_repo("alpha")
        missing = "mud-test-no-such-tool"
        recipe = {"tools": [missing], "build": [[missing]], "install": [[missing]]}
        self.registry(
            {
                "alpha": {
                    "version": "1.0.0",
                    "git": url,
                    "rev": rev,
                    "build": "commands",
                    "commands": recipe,
                    HOST: {"build": "cmake"},
                }
            }
        )
        proj = self.make_project(
            "cmake-here",
            {
                "mud.toml": '[package]\nname = "cmake-here"\nversion = "0.1.0"\n'
                '\n[dependencies]\nalpha = "1"\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertNotIn(missing, res.err, msg=repr(res))
        self.assertEqual(len(self.entries("alpha")), 1)
