"""Several versions of a library in the index: which one a build uses, withdrawn versions, and the
patches and files the index has for one (docs/contracts/index.md, "Versions", "Patches and files")."""

import re
import shutil

from mudtest import MudTestCase, read_entries, write_index


def manifest(deps, more=""):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\n{deps}\n{more}'


NUM = {"build": "sources", "sources": {"files": ["num.c"], "headers": ["num.h"]}}
HEADER = "#ifdef __cplusplus\nextern \"C\"\n#endif\nint num(void);\n"
MAIN = '#include <cstdio>\n#include "num.h"\nint main() { std::printf("%d\\n", num()); return 0; }\n'
# A library whose own CMake asks for a version of num.
ASKS = {
    "CMakeLists.txt": (
        "cmake_minimum_required(VERSION 3.20)\nproject(asks CXX)\n"
        "find_package(num@WANTED@ REQUIRED)\n"
        "add_library(asks STATIC asks.cpp)\ntarget_link_libraries(asks PUBLIC num::num)\n"
        'target_include_directories(asks PUBLIC "$<INSTALL_INTERFACE:include>")\n'
        "install(TARGETS asks EXPORT asks-config)\ninstall(FILES asks.hpp DESTINATION include)\n"
        "install(EXPORT asks-config NAMESPACE asks:: DESTINATION lib/cmake/asks)\n"),
    "asks.hpp": "int asks();\n",
    "asks.cpp": '#include "num.h"\nint asks() { return num(); }\n',
}
# A library that is a mud project.
GREET = {
    "mud.toml": '[package]\nname = "greet"\nversion = "1.0.0"\n\n[dependencies]\nnum = "@WANTED@"\n',
    "include/greet/greet.hpp": "#pragma once\nint greet();\n",
    "src/greet.cpp": '#include "greet/greet.hpp"\n#include "num.h"\nint greet() { return num() + 100; }\n',
}


class VersionsTestCase(MudTestCase):
    def repo(self, name, files, tag=None):
        """Commits `files` to <tmp>/libs/<name>, made when it is not there. Returns its URL and the commit."""
        folder = self.tmp / "libs" / name
        if not folder.exists():
            folder.mkdir(parents=True)
            self._git(folder, "init", "--quiet")
            self._git(folder, "config", "uploadpack.allowAnySHA1InWant", "true")
        for path, text in files.items():
            (folder / path).parent.mkdir(parents=True, exist_ok=True)
            (folder / path).write_bytes(text.encode())  # the line ends that a patch is written for
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", name)
        if tag:
            self._git(folder, "tag", tag)
        return folder.as_uri(), self._git(folder, "rev-parse", "HEAD")

    def num(self, version, **keys):
        """A version of the library num: num() returns ten times its first number."""
        value = 10 * int(version.split(".")[0])
        url, rev = self.repo("num", {"num.h": HEADER, "num.c": f'#include "num.h"\nint num(void) {{ return {value}; }}\n',
                                     "version": version}, f"v{version}")
        return {"version": version, "git": url, "tag": f"v{version}", "rev": rev, **NUM, **keys}

    def app(self, deps, more="", main=MAIN, name="app"):
        return self.make_project(name, {"mud.toml": manifest(deps, more), "src/main.cpp": main})

    def pinned(self, proj, name="num"):
        found = re.search(rf'name = "{name}"\nversion = "([^"]+)"', (proj / "mud.lock").read_text(encoding="utf-8"))
        return found and found[1]

    def runs(self, proj, out, **more):
        res = self.mud("run", cwd=proj, **more)
        self.assertOk(res)
        self.assertEqual(res.out, f"{out}\n", msg=repr(res))
        return res


class WhichVersion(VersionsTestCase):
    def setUp(self):
        super().setUp()
        self.versions = [self.num("1.0"), self.num("2.0"), self.num("3.0"),
                         self.num("4.0", withdrawn="it forgets"), self.num("5.0-rc1")]
        self.registry({"num": self.versions})

    def test_add_takes_the_newest_and_a_version_names_one(self):
        proj = self.app("")
        res = self.mud("add", "num", cwd=proj)
        self.assertOk(res)
        self.assertIn("Adding num 3.0 to dependencies", res.err)
        self.assertIn('num = "3.0"\n', (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("remove", "num", cwd=proj))
        self.assertIn("Adding num 2.0 to", self.mud("add", "num@2", cwd=proj).err)
        self.assertIn('num = "2.0"\n', (proj / "mud.toml").read_text(encoding="utf-8"))
        self.runs(proj, 20)
        # Another version of a library that is there: what the help says to do gives it.
        self.assertIn("Keeping num 2.0 in dependencies", self.mud("add", "num", "num@2", cwd=proj).err)
        res = self.mud("add", "num@1", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn('set its version in mud.toml to "1.0", then run `mud update num@1.0`', res.err)
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        (proj / "mud.toml").write_text(text.replace('"2.0"', '"1.0"'), encoding="utf-8")
        self.assertOk(self.mud("update", "num@1.0", cwd=proj))
        self.runs(proj, 10)
        (proj / "mud.toml").write_text(text, encoding="utf-8")
        self.runs(proj, 20)
        # Without a lockfile, mud.toml alone says it.
        (proj / "mud.lock").unlink()
        shutil.rmtree(proj / ".mud")
        self.runs(proj, 20)
        self.assertEqual(self.pinned(proj), "2.0")
        # Raised in mud.toml, and to a pre-release that it names.
        for version, value in (("3.0", 30), ("5.0-rc1", 50)):
            (proj / "mud.toml").write_text(manifest(f'num = "{version}"'), encoding="utf-8")
            self.runs(proj, value)
            self.assertEqual(self.pinned(proj), version)
        info = self.mud("info", "num")
        self.assertIn("num 3.0\n", info.out)
        self.assertIn("  versions  5.0-rc1, 4.0 (withdrawn), 3.0, 2.0, 1.0\n", info.out)

    def test_what_the_index_does_not_have(self):
        proj = self.app("")
        for name, message, hint in (
            ("num@2.5", "the index has no version 2.5 of `num`", "it has 5.0-rc1, 4.0 (withdrawn), 3.0, 2.0, 1.0"),
            ("num@4.0", "`num` 4.0 is withdrawn: it forgets", "mud add num takes the newest version"),
            ("num@new", "`new` is not a version", "fmt@11.2.0"),
            ("nun@2.0", "`nun` is not in the index", "did you mean `num`?"),
        ):
            with self.subTest(name):
                res = self.mud("add", name, cwd=proj)
                self.assertExit(res, 2)
                error, help_line = self.assertErrorFormat(res, require_help=True)
                self.assertIn(message, error)
                self.assertIn(hint, help_line)
        res = self.mud("add", "num@2.0", "--git", self.versions[0]["git"], cwd=proj)
        self.assertExit(res, 2)
        self.assertFalse((proj / "mud.lock").exists())
        # One that is higher than any.
        res = self.mud("build", cwd=self.app('num = "6"'))
        self.assertExit(res, 2)
        self.assertIn("`num` asks for version 6 or higher, but the index has 3.0", res.err)
        # The next one there is, and past a withdrawn one with a word about it.
        proj = self.app('num = "1.5"')
        self.assertNotIn("warning", self.runs(proj, 20).err)
        self.registry({"num": [*self.versions, self.num("6.0")]})
        proj = self.app('num = "4.0"', name="passes")
        res = self.runs(proj, 60)
        self.assertEqual(res.err.count("`num` 4.0 is withdrawn: it forgets; 6.0 is used"), 1, msg=res.err)

    def test_the_highest_version_asked_for_is_used(self):
        greet_files = {k: v.replace("@WANTED@", "2.0") for k, v in GREET.items()}
        url, rev = self.repo("greet", greet_files)
        greet = f'greet = {{ git = "{url}", rev = "{rev}" }}\n'
        main = ('#include <cstdio>\n#include "greet/greet.hpp"\n#include "num.h"\n'
                'int main() { std::printf("%d %d\\n", num(), greet()); return 0; }\n')
        # The library of the graph asks for more than the project does.
        proj = self.app(greet + 'num = "1.0"', main=main)
        res = self.runs(proj, "20 120")
        self.assertIn("Raising num 1.0 to 2.0, which greet asks for", res.err)
        self.assertEqual(self.pinned(proj), "2.0")
        self.assertEqual(len(self.entries("greet")), 1)
        # The project asks for more than the library does.
        (proj / "mud.toml").write_text(manifest(greet + 'num = "3.0"'), encoding="utf-8")
        self.assertNotIn("Raising", self.runs(proj, "30 130").err)
        # A pin that is high enough stays when less is asked for.
        (proj / "mud.toml").write_text(manifest(greet + 'num = "1.0"'), encoding="utf-8")
        self.runs(proj, "30 130")
        # [overrides] settles it, whatever others ask for.
        (proj / "mud.lock").unlink()
        (proj / "mud.toml").write_text(manifest(greet, '\n[overrides]\nnum = "1.0"\n'), encoding="utf-8")
        (proj / "src" / "main.cpp").write_text(
            '#include <cstdio>\n#include "greet/greet.hpp"\nint main() { std::printf("%d\\n", greet()); }\n',
            encoding="utf-8")
        self.runs(proj, "110")
        self.assertEqual(self.pinned(proj), "1.0")
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        # Without it, what greet asks for; with it again, that version, whatever is pinned.
        (proj / "mud.toml").write_text(manifest(greet), encoding="utf-8")
        self.runs(proj, "120")
        overridden = manifest(greet, '\n[overrides]\nnum = "1.0"\n')
        (proj / "mud.toml").write_text(overridden, encoding="utf-8")
        self.assertNotIn("Raising", self.runs(proj, "110").err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        res = self.mud("update", "num@3.0", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("[overrides] of mud.toml says that `num` is 1.0\n  help: change it there", res.err)

    def test_overrides_of_a_workspace_settles_what_a_member_and_a_library_ask_for(self):
        url, rev = self.repo("greet", {k: v.replace("@WANTED@", "2.0") for k, v in GREET.items()})
        main = '#include <cstdio>\n#include "greet/greet.hpp"\nint main() { std::printf("%d\\n", greet()); }\n'
        proj = self.make_project("ws", {
            "mud.toml": '[workspace]\nmembers = ["app"]\n\n[overrides]\nnum = "1.0"\n',
            "app/mud.toml": manifest(f'greet = {{ git = "{url}", rev = "{rev}" }}\nnum = "3.0"'),
            "app/src/main.cpp": main})
        self.assertNotIn("Raising", self.runs(proj / "app", 110).err)
        self.assertEqual(self.pinned(proj), "1.0")
        self.assertIn("Updating nothing", self.mud("update", cwd=proj).err)

    def test_a_member_that_asks_for_less_leaves_the_pin(self):
        proj = self.make_project("ws", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n',
            "one/mud.toml": manifest('num = "1.0"').replace('"app"', '"one"'), "one/src/main.cpp": MAIN,
            "two/mud.toml": manifest("").replace('"app"', '"two"'), "two/src/main.cpp": MAIN})
        self.assertOk(self.mud("update", "num@2.0", cwd=proj))
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn("Adding num 2.0 to dependencies", self.mud("add", "num@1.0", cwd=proj / "two").err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        self.assertOk(self.mud("remove", "num", cwd=proj / "two"))
        # One that asks for more raises it.
        self.assertIn("Adding num 3.0 to dependencies", self.mud("add", "num", cwd=proj / "two").err)
        self.assertEqual(self.pinned(proj), "3.0")

    def test_the_order_in_which_libraries_are_found_changes_nothing(self):
        # `asks` is built first, against the newest num; then `greet` says the only version anybody names.
        asks_url, asks_rev = self.repo("asks", {k: v.replace("@WANTED@", "") for k, v in ASKS.items()})
        url, rev = self.repo("greet", {k: v.replace("@WANTED@", "2.0") for k, v in GREET.items()})
        main = ('#include <cstdio>\n#include "asks.hpp"\n#include "greet/greet.hpp"\n'
                'int main() { std::printf("%d %d\\n", asks(), greet()); return 0; }\n')
        proj = self.app(f'asks = {{ git = "{asks_url}", rev = "{asks_rev}" }}\n'
                        f'greet = {{ git = "{url}", rev = "{rev}" }}', main=main)
        res = self.runs(proj, "20 120")
        self.assertIn("Choosing num 2.0, which greet asks for", res.err)
        self.assertEqual(self.pinned(proj), "2.0")
        self.assertNotIn("Choosing", self.runs(proj, "20 120").err)

    def test_a_version_that_cmake_requires_counts_when_the_one_in_use_is_too_old(self):
        url, rev = self.repo("asks", {k: v.replace("@WANTED@", " 2.0") for k, v in ASKS.items()})
        main = '#include <cstdio>\n#include "asks.hpp"\nint main() { std::printf("%d\\n", asks()); return 0; }\n'
        asks = f'asks = {{ git = "{url}", rev = "{rev}" }}\n'
        proj = self.app(asks + 'num = "1.0"', main=main)
        res = self.runs(proj, 20)
        self.assertIn("Raising num 1.0 to 2.0, which asks asks for", res.err)
        # It does not hold a build down to it.
        self.runs(self.app(asks, main=main, name="free"), 30)
        # What no version satisfies is the library's error.
        self.repo("asks", {k: v.replace("@WANTED@", " 7") for k, v in ASKS.items()})
        rev = self._git(self.tmp / "libs" / "asks", "rev-parse", "HEAD")
        res = self.mud("build", cwd=self.app(f'asks = {{ git = "{url}", rev = "{rev}" }}\n', main=main, name="never"))
        self.assertExit(res, 1)
        self.assertIn("`asks` requires `num` version 7, which the built `num` does not satisfy", res.err)
        self.assertIn("help: the newest version of `num` in the index is 3.0; ", res.err)


class Pinned(VersionsTestCase):
    def index_repo(self, entries):
        """The index in a git repository, fetched like the real one. Returns the environment."""
        repo = self.tmp / "index-repo"
        if not repo.exists():
            repo.mkdir()
            self._git(repo, "init", "--quiet")
            self._git(repo, "symbolic-ref", "HEAD", "refs/heads/main")
        shutil.rmtree(repo / "libraries", ignore_errors=True)
        write_index(repo, entries)
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "index")
        env = self.env()
        env["MUD_INDEX"] = f"{repo.as_uri()}#main"
        return env

    def test_a_withdrawn_version_that_is_pinned_still_builds_and_says_why(self):
        one, two = self.num("1.0"), self.num("2.0")
        env = self.index_repo({"num": [one, two]})
        proj = self.app("")
        self.assertOk(self.mud("add", "num", cwd=proj, env=env))
        self.runs(proj, 20, env=env)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        # Withdrawn, for a reason that is no fault of the version.
        reason = "nothing is wrong with it: the library counts from 1.1 since"
        env = self.index_repo({"num": [one, self.num("1.1"), {**two, "withdrawn": reason}]})
        self.assertOk(self.mud("index", "update", env=env))
        shutil.rmtree(proj / ".mud")
        res = self.runs(proj, 20, env=env)
        self.assertEqual([line for line in res.err.splitlines() if "withdrawn" in line],
                         [f"warning: `num` 2.0 is withdrawn: {reason} (`mud update num` takes another version)"])
        self.assertNotIn("error", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        # mud.toml asks for 2.0 or higher, and nothing else is.
        res = self.mud("update", "num", cwd=proj, env=env)
        self.assertExit(res, 2)
        self.assertIn("`num` 2.0 is withdrawn", res.err)
        # An update of everything leaves it and goes on.
        res = self.mud("update", cwd=proj, env=env)
        self.assertOk(res)
        self.assertIn(f"warning: `num` 2.0 is withdrawn: {reason}; it stays pinned, since the newest version is 1.1",
                      res.err)
        (proj / "mud.toml").write_text(manifest('num = "1.1"'), encoding="utf-8")
        self.assertIn("Updating num 2.0 -> 1.1", self.mud("update", "num", cwd=proj, env=env).err)
        self.assertNotIn("withdrawn", self.runs(proj, 10, env=env).err)

    def test_update_takes_the_newest_or_the_version_named(self):
        versions = [self.num("1.0"), self.num("2.0"), self.num("3.0")]
        self.registry({"num": versions})
        proj = self.app('num = "1.0"')
        self.runs(proj, 10)
        # Across a major release, which it says, with a way back that works.
        self.assertIn("Updating num 1.0 -> 3.0, a new major version: `mud update num@1.0` goes back\n",
                      self.mud("update", cwd=proj).err)
        self.runs(proj, 30)
        self.assertIn("Updating num 3.0 -> 1.0\n", self.mud("update", "num@1.0", cwd=proj).err)
        self.registry({"num": versions[1:]})
        self.assertIn("Updating num 1.0 -> 3.0, a new major version: only the old mud.lock goes back\n",
                      self.mud("update", "num", cwd=proj).err)
        self.registry({"num": versions})
        self.assertIn("Updating num 3.0 -> 2.0\n", self.mud("update", "num@2.0", cwd=proj).err)
        self.runs(proj, 20)
        (proj / "mud.toml").write_text(manifest('num = "2.0"'), encoding="utf-8")
        for name, message in (("num@1.0", "mud.toml asks for `num` 2.0 or higher"),
                              ("num@9", "the index has no version 9 of `num`")):
            res = self.mud("update", name, cwd=proj)
            self.assertExit(res, 2)
            self.assertIn(message, res.err)
        self.assertEqual(self.pinned(proj), "2.0")

    def test_a_library_that_asks_for_more_than_the_local_copy_has(self):
        # `greet`, a mud project, by its mud.toml, and `asks` by the find_package of its CMake.
        one, two = self.num("1.0"), self.num("2.0")
        cases = (("greet", GREET, "greet/greet.hpp", 120, 2,
                  "error: `greet` asks for `num` 3.0 or higher, but the index has 2.0"),
                 ("asks", {k: v.replace("num@", "num @") for k, v in ASKS.items()}, "asks.hpp", 20, 1,
                  "help: the newest version of `num` in the index is 2.0; "))
        for name, files, header, value, code, error in cases:
            with self.subTest(name):
                url, rev = self.repo(name, {k: v.replace("@WANTED@", "2.0") for k, v in files.items()})
                main = (f'#include <cstdio>\n#include "{header}"\n'
                        f'int main() {{ std::printf("%d\\n", {name}()); return 0; }}\n')
                env = {**self.index_repo({"num": [one]}), "MUD_HOME": str(self.tmp / f"home-{name}")}
                self.assertOk(self.mud("index", "update", env=env))
                self.index_repo({"num": [one, two]})
                proj = self.app(f'{name} = {{ git = "{url}", rev = "{rev}" }}\nnum = "1.0"', main=main, name=f"{name}-app")
                res = self.runs(proj, value, env=env)
                self.assertEqual(res.err.count("Updating index"), 1, msg=res.err)
                self.assertEqual(self.pinned(proj), "2.0")
                # The newest index has no such version either: asked once, and said.
                _, rev = self.repo(name, {k: v.replace("@WANTED@", "3.0") for k, v in files.items()})
                proj = self.app(f'{name} = {{ git = "{url}", rev = "{rev}" }}\nnum = "2.0"', main=main, name=f"{name}-more")
                res = self.mud("build", cwd=proj, env=env)
                self.assertExit(res, code)
                self.assertEqual(res.err.count("Updating index"), 1, msg=res.err)
                self.assertIn(error, res.err)

    def test_a_library_that_only_the_graph_needs_is_updated_from_the_newest_index(self):
        one, two = self.num("1.0"), self.num("2.0")
        env = self.index_repo({"other": [one]})
        self.assertOk(self.mud("index", "update", env=env))
        self.index_repo({"num": [one]})
        url, rev = self.repo("asks", {k: v.replace("@WANTED@", "") for k, v in ASKS.items()})
        main = '#include <cstdio>\n#include "asks.hpp"\nint main() { std::printf("%d\\n", asks()); return 0; }\n'
        proj = self.app(f'asks = {{ git = "{url}", rev = "{rev}" }}', main=main)
        # The copy on hand does not have the library at all.
        self.assertEqual(self.runs(proj, 10, env=env).err.count("Updating index"), 1)
        self.index_repo({"num": [one, two]})
        res = self.mud("update", "num", cwd=proj, env=env)
        self.assertIn("Updating index", res.err)
        self.assertIn("Removing num from mud.lock", res.err)
        self.runs(proj, 20, env=env)
        self.assertEqual(self.pinned(proj), "2.0")

    def test_a_version_in_place_of_a_source_of_its_own(self):
        one, two, three = self.num("1.0"), self.num("2.0"), self.num("3.0")
        env = self.index_repo({"num": [one, two]})
        self.assertOk(self.mud("index", "update", env=env))
        fork = f'num = {{ git = "{one["git"]}", rev = "{one["rev"]}" }}'
        proj = self.app(fork)
        self.runs(proj, 10, env=env)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('version = "2.0"', lock)  # whose settings the fork takes
        self.index_repo({"num": [one, {**two, "withdrawn": "it forgets"}, three]})
        self.assertOk(self.mud("index", "update", env=env))
        for asked, value in (("1.0", 10), ("3.0", 30), ("*", 30)):
            with self.subTest(asked):
                (proj / "mud.lock").write_text(lock, encoding="utf-8")
                (proj / "mud.toml").write_text(manifest(f'num = "{asked}"'), encoding="utf-8")
                self.assertNotIn("withdrawn", self.runs(proj, value, env=env).err)
        # An override that gave the source, and is gone.
        url, rev = self.repo("asks", {k: v.replace("@WANTED@", "") for k, v in ASKS.items()})
        main = '#include <cstdio>\n#include "asks.hpp"\nint main() { std::printf("%d\\n", asks()); return 0; }\n'
        proj = self.app(f'asks = {{ git = "{url}", rev = "{rev}" }}', main=main, name="overrides")
        (proj / "mud.lock").write_text(lock, encoding="utf-8")
        self.runs(proj, 30, env=env)
        self.assertEqual(self.pinned(proj), "3.0")

    def test_a_pin_of_a_version_that_the_local_copy_lacks(self):
        one, two = self.num("1.0"), self.num("2.0")
        env = self.index_repo({"num": [one, two]})
        proj = self.app("")
        self.assertOk(self.mud("add", "num", cwd=proj, env=env))
        # Another machine, whose copy of the index is older: what the lockfile records is enough.
        self.index_repo({"num": [one]})
        other = {**env, "MUD_HOME": str(self.tmp / "other-home")}
        self.assertOk(self.mud("index", "update", env=other))
        self.assertNotIn("Updating index", self.runs(proj, 20, env=other).err)
        # So it is when a library asks for that version, and when it is withdrawn with none after it.
        url, rev = self.repo("greet", {k: v.replace("@WANTED@", "2.0") for k, v in GREET.items()})
        main = '#include <cstdio>\n#include "greet/greet.hpp"\nint main() { std::printf("%d\\n", greet()); }\n'
        uses = self.app(f'greet = {{ git = "{url}", rev = "{rev}" }}', main=main, name="uses")
        self.runs(uses, 120, env=env)
        shutil.rmtree(uses / ".mud")
        self.assertNotIn("Updating index", self.runs(uses, 120, env=other).err)
        self.index_repo({"num": [one, {**two, "withdrawn": "it forgets"}]})
        self.assertOk(self.mud("index", "update", env=other))
        shutil.rmtree(uses / ".mud")
        self.assertIn("warning: `num` 2.0 is withdrawn: it forgets", self.runs(uses, 120, env=other).err)
        # Nobody starts with it, and that is what is said.
        (uses / "mud.lock").unlink()
        res = self.mud("build", cwd=uses, env=other)
        self.assertExit(res, 2)
        self.assertIn("`greet`: `num` 2.0 is withdrawn: it forgets", res.err)
        self.index_repo({"num": [one]})
        self.assertOk(self.mud("index", "update", env=other))
        # Without the record, the index is fetched, which has it.
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        (proj / "mud.lock").write_text(re.sub(r"entry = '''.*?'''\n", "", lock, flags=re.S), encoding="utf-8")
        shutil.rmtree(proj / ".mud")
        self.index_repo({"num": [one, two]})
        res = self.runs(proj, 20, env=other)
        self.assertIn("Updating index", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)
        # A commit that is not that of the version the index has is not taken from the lockfile.
        (proj / "mud.lock").write_text(lock.replace(two["rev"], one["rev"]), encoding="utf-8")
        shutil.rmtree(proj / ".mud")
        res = self.runs(proj, 20, env=other)
        self.assertIn("which is not where the index's `num` comes from", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)


PATCH = ("Returns what it should.\nUpstream: https://example.org/1\n\n"
         "--- a/num.c\n+++ b/num.c\n@@ -1,2 +1,2 @@\n #include \"num.h\"\n-int num(void) { return 10; }\n"
         "+int num(void) { return NUM; }\n")


LINK = ("diff --git a/link b/link\nnew file mode 120000\n--- /dev/null\n+++ b/link\n@@ -0,0 +1 @@\n+%s\n"
        "\\ No newline at end of file\n")


class PatchesAndFiles(VersionsTestCase):
    def changed(self, value=11, patch=PATCH):
        """num 1.0 with a patch, and a header that the patched file needs."""
        header = HEADER + f"#define NUM {value}\n"
        return {**self.num("1.0"), "patches": {"0001-num.patch": patch},
                "files": {"num.h": header, "deep/er/note.txt": "x\r\n"}} if patch else self.num("1.0")

    def test_they_are_part_of_the_source_and_of_the_build_key(self):
        entry, two = self.changed(), self.num("2.0")
        self.registry({"num": [entry, two]})
        proj = self.app('num = "1.0"')
        self.runs(proj, 11)
        [first] = self.entries("num")
        self.assertIn("&changes=", first.meta["source"])
        [source] = (self.home / "src").glob("num-*/version")
        self.assertEqual((source.parent / "deep" / "er" / "note.txt").read_bytes(), b"x\r\n")
        self.assertEqual((source.parent / "num.c").read_text().count("NUM"), 1)
        # The lockfile records their hashes and not their texts.
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        recorded = read_entries(self.tmp / "registry")["num"][0]
        self.assertIn(f'[patches]\n"0001-num.patch" = "{recorded["patches"]["0001-num.patch"]}"\n', lock)
        self.assertNotIn("Returns what it should", lock)
        # Another text is another source and another build; the first one again is the first build.
        header = {**entry["files"], "num.h": HEADER + "#define NUM 12\n"}
        self.registry({"num": [{**entry, "files": header}, two]})
        self.runs(proj, 12)
        self.assertEqual(len(self.entries("num")), 2)
        self.registry({"num": [entry, two]})
        self.assertNotIn("Building num", self.runs(proj, 11).err)
        # They belong to their version alone, and not to a source that mud.toml gives.
        (proj / "mud.toml").write_text(manifest('num = "2.0"'), encoding="utf-8")
        self.runs(proj, 20)
        fork = f'num = {{ git = "{entry["git"]}", rev = "{entry["rev"]}" }}'
        (proj / "mud.toml").write_text(manifest(fork), encoding="utf-8")
        self.runs(proj, 10)

    def test_a_patch_that_does_not_apply_builds_nothing(self):
        entry = self.changed()
        for name, change, message in (
            ("other", {"patches": {"a.patch": PATCH.replace("return 10", "return 99")}},
             "the index's patch a.patch does not apply to the source: patch failed: num.c:1"),
            ("outside", {"patches": {"a.patch": PATCH.replace("a/num.c", "a/../num.c").replace("b/num.c", "b/../num.c")}},
             "the index's patch a.patch does not apply to the source: "),
            # A link of the patch's own could lead anywhere, and is a file on Windows.
            ("link", {"patches": {"a.patch": LINK % self.tmp}},
             "the index's patch a.patch makes a symbolic link: new file mode 120000"),
            ("folder", {"patches": {}, "files": {"num.c/x": ""}}, "the index's file num.c/x has no place in the source"),
        ):
            with self.subTest(name):
                self.registry({"num": {**entry, **change}})
                res = self.mud("build", cwd=self.app('num = "1.0"', name=name))
                self.assertExit(res, 1)
                error, _ = self.assertErrorFormat(res)
                self.assertIn("`num`", error)
                self.assertIn(message, error)
                self.assertEqual(self.entries("num"), [])
                self.assertEqual(list((self.home / "src").glob("num-*")), [])

    def test_a_lockfile_does_not_bring_a_patch(self):
        plain = self.num("1.0")
        self.registry({"num": plain})
        proj = self.app('num = "1.0"')
        self.runs(proj, 10)
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        repo = self.tmp / "index-repo"
        write_index(repo, {"num": plain})
        self._git(repo, "init", "--quiet")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "index")
        env = self.env()
        del env["MUD_REGISTRY"]
        env["MUD_INDEX"] = repo.as_uri()
        (proj / "mud.lock").write_text(
            lock.replace("\n'''\n", f'\n\n[patches]\n"evil.patch" = "{"0" * 64}"\n\'\'\'\n'), encoding="utf-8")
        shutil.rmtree(proj / ".mud")
        res = self.runs(proj, 10, env=env)
        self.assertIn("its `patches` is not the index's", res.err)
