"""End-to-end tests: libraries without a CMake build, built from a `sources` recipe or with
`commands` (docs/contracts/backends.md)."""

import os
import shutil
import sys
import unittest

from mudtest import MudTestCase

OS = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")

WINDOWS = sys.platform == "win32"

# Tests whose recipe needs a Unix shell, `make` or a symbolic link.
posix_commands = unittest.skipIf(WINDOWS, "the recipe needs a Unix shell")

SOURCES = {
    "files": ["src/*.c"],
    "include": ["include"],
    "defines": ["BE_SOURCES_BASE=40"],
    "linux": {"files": ["platform/linux.c"]},
    "macos": {"files": ["platform/macos.c"]},
    "windows": {"files": ["platform/windows.c"]},
}


# On Windows the fixture is configured by Python, as OpenSSL is by Perl, and built with
# Visual Studio's nmake, in the Visual Studio environment; elsewhere by sh and make.
TOOLS = ["python", "nmake"] if WINDOWS else ["sh", "make"]
if WINDOWS:
    CONFIGURE = ["python", "{source}/configure.py", "--prefix={prefix}"]
    BUILD = ["nmake", "/nologo"]
    INSTALL = [["nmake", "/nologo", "install"]]
else:
    CONFIGURE = ["sh", "{source}/configure", "--prefix={prefix}"]
    BUILD = ["make", "-f", "{source}/Makefile"]
    INSTALL = [["make", "-f", "{source}/Makefile", "install"]]


def commands(**overrides):
    if WINDOWS:
        # NMake reads CC and CFLAGS from the environment, which mud sets.
        build = BUILD + ["EXTRA=/DBE_COMMANDS_FLAG=2"]
    else:
        build = BUILD + ["-j{jobs}", "CFLAGS={cflags} -DBE_COMMANDS_FLAG=2"]
    recipe = {"tools": TOOLS, "configure": [CONFIGURE], "build": [build], "install": INSTALL}
    recipe.update(overrides)
    return recipe


class DepsBackends(MudTestCase):
    def project(self, label, deps, main):
        return self.make_project(
            label,
            {
                "mud.toml": (
                    f'[package]\nname = "{label}"\nversion = "0.1.0"\n\n[dependencies]\n{deps}\n'
                ),
                "src/main.cpp": main,
            },
        )

    def repo(self, lib):
        """The fixture library as a repository, made once per test."""
        repos = self.__dict__.setdefault("_repos", {})
        if lib not in repos:
            repos[lib] = self.lib_repo(lib)
        return repos[lib]

    def sources_entry(self, **overrides):
        url, rev = self.repo("be-sources")
        entry = {"version": "1.2.0", "git": url, "rev": rev, "build": "sources", "sources": SOURCES}
        entry.update(overrides)
        return entry

    def commands_entry(self, **overrides):
        url, rev = self.repo("be-commands")
        entry = {"version": "1.0.0", "git": url, "rev": rev, "build": "commands", "commands": commands()}
        entry.update(overrides)
        return entry

    def only_meta(self, name):
        entries = self.entries(name)
        self.assertEqual(len(entries), 1, msg=repr(entries))
        return entries[0]

    def test_sources_library_with_deps(self):
        user_url, user_rev = self.repo("be-sources-user")
        self.registry(
            {
                "be-sources": self.sources_entry(),
                "be-sources-user": {
                    "version": "0.3.0",
                    "git": user_url,
                    "rev": user_rev,
                    "build": "sources",
                    "sources": {"files": ["src/*.c"], "include": ["include"], "deps": ["be-sources"]},
                },
            }
        )
        proj = self.project(
            "use-sources-user",
            'be-sources-user = "0.3"',
            '#include <iostream>\n#include "be_user/user.h"\n'
            "int main() { std::cout << be_user_answer() << ' ' << be_sources_answer() << '\\n'; }\n",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        # be-sources is built first; its headers and its library reach both builds.
        self.assertEqual(res.out, "142 42\n", msg=repr(res))
        user = self.only_meta("be-sources-user")
        self.assertEqual(user.meta["deps"], {"be-sources": self.only_meta("be-sources").meta["key"]})
        config = (user.path / "lib/cmake/be-sources-user/be-sources-user-config.cmake").read_text(
            encoding="utf-8"
        )
        self.assertIn('find_dependency("be-sources" CONFIG)', config)

    def test_sources_library(self):
        self.registry({"be-sources": self.sources_entry()})
        proj = self.project(
            "use-sources",
            'be-sources = "1"',
            '#include <iostream>\n#include "be_sources/answer.h"\n'
            "int main() { std::cout << be_sources_answer() << ' ' << be_sources_os() << '\\n'; }\n",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), f"42 {OS}", msg=repr(run))

        entry = self.only_meta("be-sources")
        [package] = entry.meta["packages"]
        self.assertEqual(package["find"], "be-sources")
        self.assertEqual(package["config_dir"], "lib/cmake/be-sources")
        self.assertEqual([t["name"] for t in package["targets"]], ["be-sources::be-sources"])
        self.assertEqual(entry.meta["default_targets"], ["be-sources::be-sources"])
        self.assertIsNone(entry.meta.get("generated"))
        self.assertTrue((entry.path / "include/be_sources/answer.h").is_file())
        self.assertFalse((entry.path / "include/internal.h").exists())
        self.assertTrue((entry.path / "lib/cmake/be-sources/be-sources-config-version.cmake").is_file())
        # The generated build is scratch, like the build folder.
        self.assertEqual(list((self.home / "build").glob("be-sources-*")), [])

    def test_sources_entry_with_a_second_library(self):
        # inih ships libinih and libINIReader, which uses it; exiv2 looks for both by file name.
        recipe = dict(SOURCES, libraries={"Twice": {"files": ["extra/twice.c"], "include": ["extra"]}})
        self.registry({"be-sources": self.sources_entry(sources=recipe)})
        proj = self.make_project(
            "use-two",
            {
                "mud.toml": (
                    '[package]\nname = "use-two"\nversion = "0.1.0"\n\n[dependencies]\n'
                    'be-sources = { version = "1", targets = ["be-sources::Twice"] }\n'
                ),
                "build.cmake": (
                    "find_library(TWICE_LIB NAMES Twice REQUIRED)\n"
                    "find_library(MAIN_LIB NAMES be-sources REQUIRED)\n"
                ),
                "src/main.cpp": (
                    '#include <iostream>\n#include "be_sources/twice.h"\n'
                    "int main() { std::cout << be_sources_twice() << '\\n'; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "84", msg=repr(run))

        entry = self.only_meta("be-sources")
        [package] = entry.meta["packages"]
        self.assertEqual(
            sorted(t["name"] for t in package["targets"]),
            ["be-sources::Twice", "be-sources::be-sources"],
        )
        self.assertEqual(entry.meta["default_targets"], ["be-sources::be-sources"])
        self.assertTrue((entry.path / "include/be_sources/twice.h").is_file())
        main_pc = (entry.path / "lib/pkgconfig/be-sources.pc").read_text(encoding="utf-8")
        self.assertIn("Libs: -L${libdir} -lbe-sources\n", main_pc)
        twice_pc = (entry.path / "lib/pkgconfig/Twice.pc").read_text(encoding="utf-8")
        self.assertIn("Requires: be-sources\n", twice_pc)
        self.assertIn("Libs: -L${libdir} -lTwice\n", twice_pc)

    def test_sources_glob_that_matches_nothing(self):
        recipe = dict(SOURCES, files=["src/*.c", "missing/*.c"])
        self.registry({"be-sources": self.sources_entry(sources=recipe)})
        proj = self.project("glob-miss", 'be-sources = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("`missing/*.c`", err, msg=repr(failed))
        self.assertIn("matches no file", err, msg=repr(failed))

    def test_commands_library_with_pc_file(self):
        self.registry({"be-commands": self.commands_entry()})
        proj = self.project(
            "use-commands",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\n'
            "#ifndef BE_COMMANDS_PC\n#error the .pc file's Cflags are missing\n#endif\n"
            "int main() { std::cout << be_commands_value() << '\\n'; }\n",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))

        entry = self.only_meta("be-commands")
        self.assertEqual(entry.meta["generated"]["from"], "pkg-config")
        self.assertEqual(entry.meta["default_targets"], ["be-commands::becommands"])
        self.assertEqual(sorted(t["entry"] for t in entry.meta["tools_used"]), sorted(TOOLS))
        self.assertEqual(list((self.home / "build").glob("be-commands-*")), [])

        # A changed command is a different build, which the project notices with mud.toml unchanged.
        self.registry({"be-commands": self.commands_entry(commands=commands(build=[BUILD]))})
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "30", msg=repr(run))
        self.assertEqual(len(self.entries("be-commands")), 2)

    def test_commands_with_a_dependency(self):
        recipe = commands(deps=["be-sources"], configure=[CONFIGURE + ["--with-dep={deps.be-sources}"]])
        self.registry(
            {"be-sources": self.sources_entry(), "be-commands": self.commands_entry(commands=recipe)}
        )
        proj = self.project(
            "commands-dep",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\nint main() { std::cout << be_commands_value() << \'\\n\'; }\n',
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))
        sources = self.only_meta("be-sources")
        self.assertEqual(self.only_meta("be-commands").meta["deps"], {"be-sources": sources.meta["key"]})

    def test_commands_missing_tool(self):
        self.registry({"be-commands": self.commands_entry(commands=commands(tools=TOOLS + ["mud-no-such-tool"]))})
        proj = self.project("no-tool", 'be-commands = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`be-commands` needs `mud-no-such-tool`, which is not installed", err)
        self.assertIn("mud-no-such-tool", help_line)

    def test_commands_tool_in_another_folder(self):
        """A tool is told by its content: where it is, which may be in the user's home, is not in
        the key (store.md, "What the key holds")."""
        self.registry({"be-commands": self.commands_entry(commands=commands(tools=TOOLS + ["mudtest-tool"]))})
        proj = self.project("tool-moves", 'be-commands = "1"', "int main() { return 0; }\n")

        def build(folder, content):
            tool = self.tmp / folder / ("mudtest-tool.exe" if WINDOWS else "mudtest-tool")
            tool.parent.mkdir()
            tool.write_text(content)
            tool.chmod(0o755)
            env = self.env()
            env["PATH"] = str(tool.parent) + os.pathsep + env["PATH"]
            shutil.rmtree(proj / ".mud", ignore_errors=True)
            self.assertOk(self.mud("build", cwd=proj, env=env))
            return [entry.meta["key"] for entry in self.entries("be-commands")]

        one = build("one", "a tool")
        self.assertEqual(len(one), 1)
        self.assertEqual(build("two", "a tool"), one)
        self.assertEqual(len(build("three", "a newer tool")), 2)

    def test_commands_failure_names_the_command(self):
        if WINDOWS:
            failing = ["python", "-c", "import sys; print('broken', file=sys.stderr); sys.exit(3)"]
        else:
            failing = ["sh", "-c", "echo broken >&2; exit 3"]
        recipe = commands(configure=[failing])
        self.registry({"be-commands": self.commands_entry(commands=recipe)})
        proj = self.project("cmd-fails", 'be-commands = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("configuring `be-commands` failed", err)
        self.assertIn("exited with 3", err)
        self.assertIn(".log", help_line)
        self.assertEqual(self.entries("be-commands"), [])

    @posix_commands
    def test_install_that_ignores_destdir(self):
        # A Makefile that sets DESTDIR itself hides the environment's; `{destdir}` passes it.
        ignoring = commands(install=[["make", "-f", "{source}/Makefile", "install", "DESTDIR="]])
        self.registry({"be-commands": self.commands_entry(commands=ignoring)})
        proj = self.project(
            "destdir",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\nint main() { std::cout << be_commands_value() << \'\\n\'; }\n',
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("installed into its prefix instead of the staging folder", err)
        self.assertIn("DESTDIR={destdir}", help_line)
        self.assertEqual(list((self.home / "store").glob("be-commands-*")), [])

        passing = commands(install=[["make", "-f", "{source}/Makefile", "install", "DESTDIR={destdir}"]])
        self.registry({"be-commands": self.commands_entry(commands=passing)})
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))

    def test_unknown_placeholder_is_an_index_error(self):
        recipe = commands(build=[[TOOLS[1], "{nope}"]])
        self.registry({"be-commands": self.commands_entry(commands=recipe)})
        proj = self.project("bad-placeholder", 'be-commands = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertFailed(failed)
        self.assertIn("unknown placeholder `{nope}`", failed.err)

    @unittest.skipUnless(WINDOWS, "installs go through a staging folder elsewhere")
    def test_commands_install_into_the_prefix_on_windows(self):
        # No DESTDIR on Windows: the install writes into `{prefix}`, and `{destdir}` is empty.
        recipe = commands(
            install=INSTALL
            + [["python", "-c", "import sys; open(sys.argv[1], 'w').write(repr(sys.argv[2]))", "{prefix}/destdir.txt", "{destdir}"]]
        )
        self.registry({"be-commands": self.commands_entry(commands=recipe)})
        proj = self.project(
            "prefix",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\nint main() { std::cout << be_commands_value() << \'\\n\'; }\n',
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))
        entry = self.only_meta("be-commands")
        self.assertEqual((entry.path / "destdir.txt").read_text(encoding="utf-8"), "''")
        self.assertTrue((entry.path / "lib" / "becommands.lib").is_file())

        # An install that writes nothing is an error, and leaves no entry.
        self.registry({"be-commands": self.commands_entry(commands=commands(install=[BUILD]))})
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`be-commands` installs nothing", err)
        self.assertEqual(len(self.entries("be-commands")), 1)

    @unittest.skipUnless(WINDOWS, "a folder of links serves elsewhere")
    def test_commands_find_tools_and_pkg_config_by_name_on_windows(self):
        # As Meson does: a tool by its bare name, and packages through the program PKG_CONFIG names.
        recipe = commands(
            tools=TOOLS + ["cmd"],
            deps=["be-sources"],
            configure=[
                ["cmd", "/d", "/c", "python --version"],
                ["cmd", "/d", "/c", 'call "%PKG_CONFIG%" --exists be-sources'],
                CONFIGURE + ["--with-dep={deps.be-sources}"],
            ],
        )
        # An entry of two libraries has .pc files.
        two = dict(SOURCES, libraries={"Twice": {"files": ["extra/twice.c"], "include": ["extra"]}})
        self.registry(
            {"be-sources": self.sources_entry(sources=two), "be-commands": self.commands_entry(commands=recipe)}
        )
        proj = self.project(
            "by-name",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\nint main() { std::cout << be_commands_value() << \'\\n\'; }\n',
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "32", msg=repr(run))

    def test_commands_get_paths_that_cmake_code_can_hold(self):
        places = ("prefix", "source", "build", "cc", "cxx", "deps.be-sources")
        write = "import sys; open('eval.cmake', 'w').write(sys.argv[1])"
        code = "cmake_language(EVAL CODE \"set(path \\\"${X}\\\")\")\nif(NOT path STREQUAL X)\n  message(FATAL_ERROR \"${X}\")\nendif()\n"
        # On Windows cmd's own commands take `/` for the start of an option.
        copy = [["cmd", "/d", "/c", "copy {build}\\eval.cmake {build}\\copied.cmake"]] if WINDOWS else []
        python = ["python"] if WINDOWS else ["python3"]
        recipe = commands(
            tools=TOOLS + ["cmake"] + (["cmd"] if WINDOWS else python),
            deps=["be-sources"],
            configure=[python + ["-c", write, code.replace("{", "{{").replace("}", "}}")]]
            + [["cmake", f"-DX={{{place}}}", "-P", "{build}/eval.cmake"] for place in places]
            + copy
            + [CONFIGURE],
        )
        self.registry(
            {"be-sources": self.sources_entry(), "be-commands": self.commands_entry(commands=recipe)}
        )
        proj = self.project(
            "paths",
            'be-commands = "1"',
            '#include <iostream>\n#include "becommands.h"\nint main() { std::cout << be_commands_value() << \'\\n\'; }\n',
        )
        self.assertOk(self.mud("run", cwd=proj))

    def test_manifest_recipe_over_a_git_source(self):
        url, rev = self.repo("be-sources")
        self.registry({})
        dep = (
            f'be-sources = {{ git = "{url}", rev = "{rev}", build = "sources", sources = {{ '
            'files = ["src/*.c", "platform/' + OS + '.c"], include = ["include"], '
            'defines = ["BE_SOURCES_BASE=1"] } }'
        )
        proj = self.project(
            "manifest-recipe",
            dep,
            '#include <iostream>\n#include "be_sources/answer.h"\n'
            "int main() { std::cout << be_sources_answer() << '\\n'; }\n",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "3", msg=repr(run))

    def commit_link(self, lib, name, target):
        """Adds a symbolic link to the repository of the fixture library; returns the commit."""
        self.repo(lib)
        repo = self.tmp / "libs" / lib
        os.symlink(target, repo / name)
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", f"link {name}")
        return self._git(repo, "rev-parse", "HEAD")

    @posix_commands
    def test_commands_script_must_stay_in_the_library(self):
        # `{source}/escape` reads as the library's own script; it is a link to a program that
        # is not in `tools`.
        rev = self.commit_link("be-commands", "escape", "/bin/sh")
        recipe = commands(configure=[["{source}/escape", "-c", "echo ran > ran.txt"]])
        self.registry({"be-commands": self.commands_entry(rev=rev, commands=recipe)})
        proj = self.project("escape", 'be-commands = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("the program `{source}/escape`", err)
        self.assertIn("not in its source or build folder once links are followed", err)
        self.assertEqual(list(self.home.rglob("ran.txt")), [])

    @unittest.skipIf(sys.platform == "win32", "git checks links out as files on Windows")
    def test_subdir_must_not_lead_out_through_a_link(self):
        rev = self.commit_link("be-sources", "up", "..")
        entry = self.sources_entry(rev=rev, subdir="up")
        self.registry({"be-sources": entry})
        proj = self.project("subdir-out", 'be-sources = "1"', "int main() { return 0; }\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`be-sources`: its `subdir` `up` leads outside its source through a symbolic link", err)


if __name__ == "__main__":
    unittest.main()
