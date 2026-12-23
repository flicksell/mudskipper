"""Which programs mud starts, whatever a project, a dependency or a folder on PATH has under the
same names (store.md, "Running git"; backends.md, "Running"; toolchain.md, "Build environment")."""

import os
import shutil
import subprocess
import sys
import unittest

from mudtest import MudTestCase

WINDOWS = sys.platform == "win32"
# What mud, CMake, Ninja, git and the compilers start by name.
NAMES = ("ar", "as", "awk", "c++", "cc", "cl", "clang", "clang++", "clang-cl", "cmake", "cmd", "curl",
         "env", "gcc", "g++", "git", "ld", "lib", "link", "make", "mt", "ninja", "nmake", "perl",
         "pkg-config", "powershell", "python", "python3", "ranlib", "rc", "sed", "sh", "ssh", "tar",
         "uname", "vswhere", "where", "which", "xcrun", "xcode-select")
LEAF_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_leaf.hpp"\n'
    'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n'
)


class ProgramsTestCase(MudTestCase):
    def setUp(self):
        super().setUp()
        self.registry({})
        self.mark = self.tmp / "ran"

    def stand_ins(self, folder, names=NAMES, scripts_only=False):
        """Puts programs with these names into `folder` that write self.mark when they run."""
        folder.mkdir(parents=True, exist_ok=True)
        if not WINDOWS:
            for name in names:
                if (folder / name).is_dir():
                    continue
                (folder / name).write_text(f"#!/bin/sh\necho {name} >> '{self.mark}'\nexit 1\n",
                                           encoding="utf-8")
                (folder / name).chmod(0o755)
            return
        for name in names:
            for extension in (".bat", ".cmd"):
                (folder / (name + extension)).write_text(
                    f'@echo {name}{extension}>> "{self.mark}"\n@exit /b 1\n', encoding="utf-8")
        if not scripts_only:
            for name in names:
                shutil.copy2(self.marking_program(), folder / f"{name}.exe")

    def marking_program(self):
        """A program that writes self.mark, built by mud: Windows starts no script by its name."""
        program = self.tmp / "marker" / ".mud" / "build" / "dev" / "bin" / "marker.exe"
        if not program.exists():
            proj = self.make_project("marker", {
                "mud.toml": '[package]\nname = "marker"\nversion = "0.1.0"\n',
                "src/main.c": "#define _CRT_SECURE_NO_WARNINGS\n#include <stdio.h>\n"
                              "int main(int argc, char** argv) {\n"
                              f'  FILE* f = fopen("{self.mark.as_posix()}", "a");\n'
                              '  if (f) { fprintf(f, "%s\\n", argc ? argv[0] : ""); fclose(f); }\n'
                              "  return 1;\n}\n",
            })
            self.assertOk(self.mud("build", cwd=proj))
        return program

    def app(self, dependencies, main=LEAF_MAIN, name="app"):
        return self.make_project(name, {
            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 17\n\n'
                        f"[dependencies]\n{dependencies}\n",
            "src/main.cpp": main,
        })

    def assertNotRun(self, res=None):
        ran = self.mark.read_text(encoding="utf-8") if self.mark.exists() else ""
        self.assertEqual(ran, "", msg=repr(res))


class Programs(ProgramsTestCase):
    def test_a_program_in_the_folder_of_the_project_or_of_a_dependency(self):
        """Windows looks for a program in the current folder before PATH."""
        url, _ = self.lib_repo("basic-leaf")
        repo = self.tmp / "libs" / "basic-leaf"
        self.stand_ins(repo)
        self._git(repo, "add", "--all", "--force")
        self._git(repo, "commit", "--quiet", "--message", "programs")
        rev = self._git(repo, "rev-parse", "HEAD")
        archive, sha256 = self.lib_archive("basic-opts")
        proj = self.app(f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}\n'
                        f'basic-opts = {{ url = "{archive}", sha256 = "{sha256}" }}')
        self.stand_ins(proj)
        self._git(proj, "init", "--quiet")
        self.mark.unlink(missing_ok=True)
        for command in ("status", "tree", "doctor", "update", "build", "test", "clean", "run"):
            res = self.mud(command, cwd=proj)
            self.assertNotRun(res)
        self.assertOk(res)
        self.assertEqual(res.out, "leaf=42\n")

        # A project with its own CMake, which runs from its folder.
        wrapped = self.make_project("wrapped", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(wrapped C)\n"
                              "add_executable(wrapped main.c)\n",
            "main.c": "int main(void) { return 0; }\n",
        })
        self.stand_ins(wrapped)
        # Not with a CC that is a bare name (`gcc`), as the CI sets it: such a project gets the
        # user's variables as they are (wrapped.md), and CMake itself takes a file of that name in
        # the folder it runs from. mud never adds one: what it sets on Windows is a whole path.
        whole = {name: shutil.which(os.environ[name]) for name in ("CC", "CXX")
                 if os.environ.get(name) and shutil.which(os.environ[name])}
        for compiler in ({"CC": None, "CXX": None}, whole):
            with self.subTest(compiler=compiler):
                shutil.rmtree(wrapped / ".mud", ignore_errors=True)
                self.mark.unlink(missing_ok=True)
                env = {name: value for name, value in {**self.env(), **compiler}.items()
                       if value is not None}
                res = self.mud("build", cwd=wrapped, env=env)
                self.assertNotRun(res)
                self.assertOk(res)

    @unittest.skipUnless(WINDOWS, "elsewhere a script is a program like any other")
    def test_a_script_with_the_name_of_a_program_is_not_the_program(self):
        """`git.bat` before `git.exe` on PATH: Windows hands a script to cmd, which reads its
        arguments (a URL, a file name) as commands."""
        url, rev = self.lib_repo("basic-leaf")
        archive, sha256 = self.lib_archive("basic-opts")
        proj = self.app(f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}\n'
                        f'basic-opts = {{ url = "{archive}", sha256 = "{sha256}" }}')
        self.stand_ins(self.tmp / "scripts", scripts_only=True)
        env = self.env()
        env["PATH"] = f"{self.tmp / 'scripts'};{env['PATH']}"
        res = self.mud("run", cwd=proj, env=env)
        self.assertNotRun(res)
        self.assertOk(res)

    @unittest.skipUnless(WINDOWS, "elsewhere a script is a program like any other")
    def test_a_tool_of_a_recipe_that_is_only_a_script_is_missing(self):
        url, rev = self.lib_repo("basic-leaf")
        self.stand_ins(self.tmp / "scripts", ("only-a-script",), scripts_only=True)
        proj = self.app(
            f'\n[dependencies.basic-leaf]\ngit = "{url}"\nrev = "{rev}"\nbuild = "commands"\n'
            '[dependencies.basic-leaf.commands]\ntools = ["only-a-script"]\n'
            'build = [["only-a-script", "x"]]\ninstall = [["only-a-script", "y"]]')
        env = self.env()
        env["PATH"] = f"{self.tmp / 'scripts'};{env['PATH']}"
        res = self.mud("build", cwd=proj, env=env)
        self.assertExit(res, 1)
        self.assertIn("`only-a-script`, which is not installed", self.assertErrorFormat(res)[0])
        self.assertNotRun(res)

    @unittest.skipUnless(WINDOWS, "elsewhere the names of variables have a case")
    def test_the_case_of_path_does_not_matter(self):
        """Windows' own programs set `Path`, and others `PATH`."""
        url, rev = self.lib_repo("basic-leaf")
        proj = self.app(f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}')
        for name in ("Path", "path"):
            with self.subTest(name):
                env = self.env()
                env[name] = env.pop("PATH")
                shutil.rmtree(proj / ".mud", ignore_errors=True)
                self.assertOk(self.mud("run", cwd=proj, env=env))
                self.assertOk(self.mud("update", cwd=proj, env=env))

    def test_an_empty_part_of_path_is_not_the_current_folder(self):
        url, rev = self.lib_repo("basic-leaf")
        proj = self.app(f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}')
        self.stand_ins(proj, ("git", "curl", "cc", "c++", "cl", "ninja", "cmake"))
        self.mark.unlink(missing_ok=True)
        env = self.env()
        env["PATH"] = os.pathsep + env["PATH"] + os.pathsep
        res = self.mud("update", cwd=proj, env=env)
        self.assertNotRun(res)
        self.assertOk(res)


class GitSettings(ProgramsTestCase):
    """What git is told by the machine it runs on, not by a repository."""

    def test_the_users_hooks_and_templates_do_not_run(self):
        """They are for the user's own repositories, not for what mud fetches into."""
        url, rev = self.lib_repo("basic-leaf")
        run = f"echo x >> '{self.mark.as_posix()}'; false"
        hooks = self.tmp / "template" / "hooks"
        hooks.mkdir(parents=True)
        for hook in ("post-checkout", "reference-transaction", "post-index-change"):
            (hooks / hook).write_text(f"#!/bin/sh\n{run}\n", encoding="utf-8")
            (hooks / hook).chmod(0o755)
        config = self.tmp / "gitconfig"
        for name, value in {
            "init.templateDir": hooks.parent.as_posix(), "core.hooksPath": hooks.as_posix(),
            "core.fsmonitor": run, "core.pager": run, "diff.external": run,
            "core.attributesFile": (self.tmp / "attributes").as_posix(),
            "filter.x.smudge": run, "filter.x.required": "true",
        }.items():
            self._git(self.tmp, "config", "--file", config, name, value)
        (self.tmp / "attributes").write_text("* filter=x\n", encoding="utf-8")
        env = {**self.env(), "GIT_CONFIG_GLOBAL": str(config)}
        # They do run for what the user clones.
        plain = {name: value for name, value in env.items() if name != "GIT_CONFIG_NOSYSTEM"}
        subprocess.run(["git", "clone", "--quiet", url, "own"], cwd=self.tmp, env=plain,
                       capture_output=True, timeout=60)
        self.assertTrue(self.mark.exists())
        self.mark.unlink()
        for source in (f'rev = "{rev}"', 'tag = "v1"', 'branch = "main"'):
            with self.subTest(source):
                shutil.rmtree(self.tmp / "app", ignore_errors=True)
                proj = self.app(f'basic-leaf = {{ git = "{url}", {source} }}')
                self._git(proj, "init", "--quiet")
                res = self.mud("run", cwd=proj, env=env)
                self.assertNotRun(res)
                self.assertOk(res)

    def test_a_hook_that_runs_mud_gives_it_no_repository(self):
        """git sets GIT_DIR and others for its hooks: mud fetches into none of them."""
        url, rev = self.lib_repo("basic-leaf")
        proj = self.app(f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}')
        (proj / ".gitignore").write_text(".mud/\nmud.lock\ncompile_commands.json\n", encoding="utf-8")
        self._git(proj, "init", "--quiet")
        self._git(proj, "add", "--all")
        self._git(proj, "commit", "--quiet", "--message", "x")
        head = self._git(proj, "rev-parse", "HEAD")
        env = {**self.env(), "GIT_DIR": str(proj / ".git"), "GIT_WORK_TREE": str(proj),
               "GIT_INDEX_FILE": str(proj / ".git" / "index"), "GIT_PREFIX": "src/",
               "GIT_OBJECT_DIRECTORY": str(proj / ".git" / "objects")}
        self.assertOk(self.mud("run", cwd=proj, env=env))
        self.assertOk(self.mud("update", cwd=proj, env=env))
        self.assertEqual(self._git(proj, "rev-parse", "HEAD"), head)
        self.assertEqual(self._git(proj, "status", "--porcelain"), "")
        self.assertFalse((proj / ".git" / "FETCH_HEAD").exists())

    def test_a_url_that_is_a_command_or_an_option_runs_nothing(self):
        run = f"touch% {self.mark.as_posix()}"
        for number, given in enumerate((f"ext::sh -c {run}", f"--upload-pack=touch {self.mark.as_posix()}",
                                        "fd::7", f"ssh://-oProxyCommand=touch%20{self.mark.as_posix()}/x")):
            with self.subTest(url=given):
                proj = self.app(f'basic-leaf = {{ git = "{given}", tag = "v1" }}', name=f"app{number}")
                for command in ("build", "update"):
                    res = self.mud(command, cwd=proj)
                    self.assertNotRun(res)
                    self.assertFailed(res)
                    self.assertErrorFormat(res)
                res = self.mud("add", "other", f"--git={given}", cwd=proj)
                self.assertNotRun(res)
                self.assertFailed(res)


if __name__ == "__main__":
    unittest.main()
