"""End-to-end tests for `mud new` and `mud init`."""

import re

from mudtest import MudTestCase


class NewInitTest(MudTestCase):
    def _assert_starter_manifest(self, manifest_path, expected_name):
        self.assertTrue(manifest_path.is_file(), msg=f"missing {manifest_path}")
        text = manifest_path.read_text(encoding="utf-8")
        self.assertRegex(text, rf'name\s*=\s*"{re.escape(expected_name)}"')
        self.assertRegex(text, r'version\s*=\s*"0\.1\.0"')
        self.assertRegex(text, r"cpp\s*=\s*20\b")

    def _assert_starter_gitignore(self, gitignore_path):
        self.assertTrue(gitignore_path.is_file(), msg=f"missing {gitignore_path}")
        text = gitignore_path.read_text(encoding="utf-8")
        self.assertIn(".mud/", text)
        self.assertIn("compile_commands.json", text)

    def test_new_bin_creates_builds_runs_and_tests(self):
        res = self.mud("new", "game", cwd=self.tmp)
        self.assertOk(res)
        self.assertStatusLine(res, "Creating")

        proj = self.tmp / "game"
        self._assert_starter_manifest(proj / "mud.toml", "game")
        self.assertTrue((proj / "src" / "main.cpp").is_file())
        self._assert_starter_gitignore(proj / ".gitignore")

        self.assertOk(self.mud("build", cwd=proj))

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "Hello from game!\n", msg=repr(run_res))

        self.assertOk(self.mud("test", cwd=proj))

    def test_new_lib_creates_builds_and_tests(self):
        res = self.mud("new", "calc", "--lib", cwd=self.tmp)
        self.assertOk(res)
        self.assertStatusLine(res, "Creating")

        proj = self.tmp / "calc"
        self._assert_starter_manifest(proj / "mud.toml", "calc")
        self.assertTrue((proj / "include" / "calc" / "calc.hpp").is_file())
        self.assertTrue((proj / "src" / "calc.cpp").is_file())
        self.assertTrue((proj / "tests" / "add.cpp").is_file())
        self._assert_starter_gitignore(proj / ".gitignore")

        self.assertOk(self.mud("build", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

        # Verify the contracted signature int calc::add(int, int) in include/calc/calc.hpp.
        (proj / "tests" / "check_sig.cpp").write_text(
            '#include "calc/calc.hpp"\n'
            "int main() {\n"
            "  int (*fn)(int, int) = &calc::add;\n"
            "  return fn(10, 32) == 42 ? 0 : 1;\n"
            "}\n",
            encoding="utf-8",
        )
        self.assertOk(self.mud("test", cwd=proj))

    def test_new_fails_if_folder_exists(self):
        existing = self.tmp / "game"
        existing.mkdir()
        sentinel = existing / "keep.txt"
        sentinel.write_text("do not touch\n", encoding="utf-8")

        res = self.mud("new", "game", cwd=self.tmp)
        self.assertFailed(res)
        self.assertErrorFormat(res)
        self.assertEqual(sentinel.read_text(encoding="utf-8"), "do not touch\n")

    def test_init_bin_creates_builds_and_runs(self):
        proj = self.tmp / "hello"
        proj.mkdir()

        res = self.mud("init", cwd=proj)
        self.assertOk(res)

        self._assert_starter_manifest(proj / "mud.toml", "hello")
        self.assertTrue((proj / "src" / "main.cpp").is_file())
        self._assert_starter_gitignore(proj / ".gitignore")

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "Hello from hello!\n", msg=repr(run_res))

    def test_init_lib_creates_builds_and_tests(self):
        proj = self.tmp / "mylib"
        proj.mkdir()

        res = self.mud("init", "--lib", cwd=proj)
        self.assertOk(res)

        self._assert_starter_manifest(proj / "mud.toml", "mylib")
        self.assertTrue((proj / "include" / "mylib" / "mylib.hpp").is_file())
        self.assertTrue((proj / "src" / "mylib.cpp").is_file())
        self.assertTrue((proj / "tests" / "add.cpp").is_file())
        self._assert_starter_gitignore(proj / ".gitignore")

        self.assertOk(self.mud("test", cwd=proj))

    def test_init_never_overwrites_existing_files(self):
        proj = self.tmp / "keepme"
        (proj / "src").mkdir(parents=True)

        custom_main = (
            "#include <cstdio>\n"
            'int main() { std::puts("custom keepme"); return 0; }\n'
        )
        custom_gitignore = "# user gitignore\n*.tmp\n"
        (proj / "src" / "main.cpp").write_text(custom_main, encoding="utf-8")
        (proj / ".gitignore").write_text(custom_gitignore, encoding="utf-8")

        res = self.mud("init", cwd=proj)
        self.assertOk(res)
        self.assertEqual(
            (proj / "src" / "main.cpp").read_text(encoding="utf-8"), custom_main
        )
        self.assertEqual(
            (proj / ".gitignore").read_text(encoding="utf-8"), custom_gitignore
        )
        self._assert_starter_manifest(proj / "mud.toml", "keepme")

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "custom keepme\n", msg=repr(run_res))

        # Running init again must not overwrite an existing mud.toml either.
        custom_manifest = (
            '[package]\nname = "keepme"\nversion = "9.9.9"\ncpp = 20\n'
        )
        (proj / "mud.toml").write_text(custom_manifest, encoding="utf-8")
        res2 = self.mud("init", cwd=proj)
        self.assertOk(res2)
        self.assertEqual(
            (proj / "mud.toml").read_text(encoding="utf-8"), custom_manifest
        )
        self.assertEqual(res2.err, "     Keeping mud.toml, which is there already\n", msg=repr(res2))

    def test_init_isolated_refuses_a_manifest_that_is_there(self):
        proj = self.make_project("there", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(there)\n",
            "mud.toml": '[package]\nname = "there"\nversion = "0.1.0"\n'
                        '[cmake]\nroot = "CMakeLists.txt"\nfrom-machine = ["*"]\n',
        })
        res = self.mud("init", "--isolated", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("from-machine", res.err, msg=repr(res))

    def test_agents_md_is_written_unless_switched_off_and_never_replaced(self):
        env = self.env()
        env.pop("MUD_NO_AGENTS", None)
        self.assertOk(self.mud("new", "app", env=env))
        text = (self.tmp / "app" / "AGENTS.md").read_text(encoding="utf-8")
        for part in ("mud build", "mud run", "mud test", "mud add <name>", "mud search",
                     "mud.toml", ".mud/", "mud help <topic>"):
            self.assertIn(part, text)

        self.assertOk(self.mud("new", "flagged", "--no-agents", env=env))
        self.assertFalse((self.tmp / "flagged" / "AGENTS.md").exists())

        env["MUD_NO_AGENTS"] = "1"
        self.assertOk(self.mud("new", "by-env", env=env))
        self.assertFalse((self.tmp / "by-env" / "AGENTS.md").exists())

        env.pop("MUD_NO_AGENTS")
        proj = self.make_project("kept", {"AGENTS.md": "ours\n"})
        self.assertOk(self.mud("init", cwd=proj, env=env))
        self.assertEqual((proj / "AGENTS.md").read_text(encoding="utf-8"), "ours\n")
