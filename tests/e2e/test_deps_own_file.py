"""End-to-end tests: a library's own file, `mud-package.toml` at the root of its source
(docs/contracts/index.md, "The library's own file")."""

import sys
import unittest

from mudtest import MudTestCase

OS = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")

OPTS_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_opts.hpp"\n'
    'int main() { std::printf("%d,%d,%s\\n", basic_opts_flag(), basic_opts_num(), basic_opts_label()); }\n'
)

OWN_OPTS = (
    'name = "basic-opts"\n'
    'version = "1.0.0"\n'
    'targets = ["basic-opts::basic-opts"]\n'
    'options = { BASIC_FLAG = true, BASIC_NUM = 5, BASIC_LABEL = "own" }\n'
)


class DepsOwnFile(MudTestCase):
    def project(self, label, deps, main):
        return self.make_project(
            label,
            {
                "mud.toml": f'[package]\nname = "{label}"\nversion = "0.1.0"\n\n[dependencies]\n{deps}\n',
                "src/main.cpp": main,
            },
        )

    def own_repo(self, lib, own_file):
        """The fixture library as a repository whose second commit adds its own file."""
        url, _ = self.lib_repo(lib)
        return url, self.lib_commit(lib, {"mud-package.toml": own_file})

    def run_ok(self, proj):
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        return run.out.strip()

    def test_own_file_alone_and_in_the_build_key(self):
        url, _ = self.own_repo("basic-opts", OWN_OPTS)
        proj = self.project("own-alone", f'basic-opts = {{ git = "{url}", branch = "main" }}', OPTS_MAIN)
        self.assertEqual(self.run_ok(proj), "1,5,own")
        self.assertEqual(len(self.entries("basic-opts")), 1)

        # The same settings written in mud.toml are the same build: the key covers what came
        # from the file, not where it came from.
        same = self.project(
            "own-same",
            f'basic-opts = {{ git = "{url}", branch = "main", '
            'options = { BASIC_FLAG = true, BASIC_NUM = 5, BASIC_LABEL = "own" } }',
            OPTS_MAIN,
        )
        self.assertEqual(self.run_ok(same), "1,5,own")
        self.assertEqual(len(self.entries("basic-opts")), 1)

    def test_index_over_the_own_file_and_mud_toml_over_both(self):
        url, rev = self.own_repo("basic-opts", OWN_OPTS)
        self.registry(
            {"basic-opts": {"version": "1.0.0", "git": url, "rev": rev, "options": {"BASIC_NUM": 10}}}
        )
        # The index wins key by key; the file's other settings stay.
        proj = self.project("own-index", 'basic-opts = "1"', OPTS_MAIN)
        self.assertEqual(self.run_ok(proj), "1,10,own")

        # mud.toml wins over both.
        (proj / "mud.toml").write_text(
            '[package]\nname = "own-index"\nversion = "0.1.0"\n\n[dependencies]\n'
            'basic-opts = { version = "1", options = { BASIC_LABEL = "mine" } }\n',
            encoding="utf-8",
        )
        self.assertEqual(self.run_ok(proj), "1,10,mine")
        self.assertEqual(len(self.entries("basic-opts")), 2)

    def test_sources_recipe_in_the_own_file(self):
        url, _ = self.own_repo(
            "be-sources",
            'build = "sources"\n\n'
            "[sources]\n"
            'files = ["src/*.c"]\n'
            'include = ["include"]\n'
            'defines = ["BE_SOURCES_BASE=40"]\n\n'
            '[sources.linux]\nfiles = ["platform/linux.c"]\n\n'
            '[sources.macos]\nfiles = ["platform/macos.c"]\n\n'
            '[sources.windows]\nfiles = ["platform/windows.c"]\n',
        )
        proj = self.project(
            "own-sources",
            f'be-sources = {{ git = "{url}", branch = "main" }}',
            '#include <iostream>\n#include "be_sources/answer.h"\n'
            "int main() { std::cout << be_sources_answer() << ' ' << be_sources_os() << '\\n'; }\n",
        )
        self.assertEqual(self.run_ok(proj), f"42 {OS}")

    def test_a_refused_key_names_the_file(self):
        url, _ = self.own_repo("basic-leaf", 'subdir = "src"\n')
        proj = self.project(
            "own-refused", f'basic-leaf = {{ git = "{url}", branch = "main" }}', "int main() { return 0; }\n"
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`basic-leaf`", err)
        self.assertIn("mud-package.toml:1: `subdir` cannot be set in a library's own mud-package.toml", err)
        self.assertIn("mud.toml", help_line)

    def test_commands_recipe_in_the_own_file_says_where_it_comes_from(self):
        if sys.platform == "win32":
            # Configured by Python and built with Visual Studio's nmake.
            recipe = (
                'tools = ["python", "nmake"]\n'
                'configure = [["python", "{source}/configure.py", "--prefix={prefix}"]]\n'
                'build = [["nmake", "/nologo", "EXTRA=/DBE_COMMANDS_FLAG=2"]]\n'
                'install = [["nmake", "/nologo", "install"]]\n'
            )
        else:
            recipe = (
                'tools = ["sh", "make"]\n'
                'configure = [["sh", "{source}/configure", "--prefix={prefix}"]]\n'
                'build = [["make", "-f", "{source}/Makefile", "-j{jobs}", "CFLAGS={cflags} -DBE_COMMANDS_FLAG=2"]]\n'
                'install = [["make", "-f", "{source}/Makefile", "install"]]\n'
            )
        url, _ = self.own_repo("be-commands", 'build = "commands"\n\n[commands]\n' + recipe)
        proj = self.project(
            "own-commands",
            f'be-commands = {{ git = "{url}", branch = "main" }}',
            '#include <iostream>\n#include "becommands.h"\n'
            "int main() { std::cout << be_commands_value() << '\\n'; }\n",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))
        self.assertIn("       Using the `commands` recipe of `be-commands`'s own mud-package.toml", run.err)

        # The user can refuse it: nothing runs, and the error says how to give a recipe instead.
        other_home = self.tmp / "other-home"
        other_home.mkdir()
        refused = dict(self.env(), MUD_NO_PACKAGE_COMMANDS="1", MUD_HOME=str(other_home))
        failed = self.mud("build", cwd=proj, env=refused)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`be-commands` would be built with the `commands` recipe of its own mud-package.toml", err)
        self.assertIn("MUD_NO_PACKAGE_COMMANDS", help_line)
        self.assertNotIn("Building be-commands", failed.err)

    def test_commands_recipe_a_library_gives_in_its_mud_toml_can_be_refused(self):
        # A library that is a mud project says how one of its own dependencies is built.
        url, rev = self.lib_repo("basic-leaf")
        ran = self.tmp / "ran"
        code = f"open({str(ran)!r}, 'w').close()".replace("\\", "/")
        self.make_project(
            "gives-recipe",
            {
                "mud.toml": (
                    '[package]\nname = "gives-recipe"\nversion = "0.1.0"\n\n[lib]\n\n'
                    f'[dependencies.leaf]\ngit = "{url}"\nrev = "{rev}"\nbuild = "commands"\n\n'
                    '[dependencies.leaf.commands]\ntools = ["python3"]\n'
                    f'build = [["python3", "-c", "{code}"]]\ninstall = [["python3", "-c", "{code}"]]\n'
                ).replace("python3", "python" if sys.platform == "win32" else "python3"),
                "include/gives_recipe.h": "int gives_recipe();\n",
                "src/gives_recipe.cpp": "int gives_recipe() { return 1; }\n",
            },
        )
        proj = self.project(
            "takes-recipe", 'gives-recipe = { path = "../gives-recipe" }', "int main() { return 0; }\n"
        )
        failed = self.mud("build", cwd=proj, env=dict(self.env(), MUD_NO_PACKAGE_COMMANDS="1"))
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`leaf` would be built with the `commands` recipe of `gives-recipe`'s mud.toml", err)
        self.assertIn("MUD_NO_PACKAGE_COMMANDS", help_line)
        self.assertFalse(ran.exists())

        # Without it the recipe runs, and mud says whose it is. It installs nothing.
        allowed = self.mud("build", cwd=proj)
        self.assertIn("Using the `commands` recipe of `gives-recipe`'s mud.toml for `leaf`", allowed.err)
        self.assertTrue(ran.exists())


if __name__ == "__main__":
    unittest.main()
