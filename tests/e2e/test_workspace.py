"""End-to-end tests: several packages as one build (docs/contracts/workspace.md)."""

import json
import os
import sys

from mudtest import MudTestCase

EXE = ".exe" if sys.platform == "win32" else ""


def warnings(completed):
    return [line for line in completed.err.splitlines() if line.startswith("warning: ")]


def touch_later(path, text):
    """Writes `path` with a time that Ninja sees as newer than what was built."""
    path.write_text(text, encoding="utf-8")
    stat = path.stat()
    os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns + 2_000_000_000))


class WorkspaceTestCase(MudTestCase):
    def workspace(self):
        """The fixture: the library `greet` with a test, the application `app` that uses it, and
        `tool`, which uses nothing. `greet` and `app` share the index package `basic-leaf`."""
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}})
        return self.project("workspace")

    def programs(self, root, profile="dev"):
        """The programs in the build folder, without `.exe`."""
        folder = root / ".mud" / "build" / profile / "bin"
        if not folder.is_dir():
            return set()
        kept = (path for path in folder.iterdir() if path.suffix in ("", ".exe"))
        return {path.name.removesuffix(".exe") for path in kept if path.is_file()}

    def program(self, root, name):
        return root / ".mud" / "build" / "dev" / "bin" / (name + EXE)

    def assertRuns(self, completed, out):
        self.assertOk(completed)
        self.assertEqual(completed.out, out, msg=repr(completed))


class Builds(WorkspaceTestCase):
    def test_every_member_in_one_build(self):
        root = self.workspace()
        first = self.mud("build", cwd=root)
        self.assertOk(first)
        self.assertEqual(first.err.count("Configuring "), 1, msg=repr(first))
        self.assertIn(" Configuring workspace (dev)\n", first.err)
        self.assertEqual(self.programs(root), {"app", "tool", "test_greet_value", "test_app_starts"})
        # A member is a part of the build and no store entry; what two members use is one.
        self.assertEqual(self.entries("greet"), [])
        self.assertEqual(len(self.entries("basic-leaf")), 1)
        # One of each, at the root.
        for folder in ("greet", "apps/app", "apps/tool"):
            for name in (".mud", "mud.lock", "compile_commands.json"):
                self.assertFalse((root / folder / name).exists(), msg=f"{folder}/{name}")
        lock = (root / "mud.lock").read_text(encoding="utf-8")
        self.assertEqual(lock.count("[[package]]"), 1, msg=lock)
        commands = json.loads((root / "compile_commands.json").read_text(encoding="utf-8"))
        files = {entry["file"].replace("\\", "/").rsplit("/", 1)[-1] for entry in commands}
        self.assertEqual(
            files - {"mud-no-window.cpp"},  # a source of mud's, with Visual C++
            {"greet.cpp", "greet_value.cpp", "main.cpp", "app_starts.cpp"}, msg=files
        )

        self.assertIn("] Building CXX object apps/app/src/main.cpp.o", first.err.replace("\\", "/"))

        # Nothing to do: nothing is loaded, configured or said, at the root and in a member.
        for args, folder in (((), "."), (("-p", "tool"), "."), ((), "apps/app")):
            again = self.mud("build", *args, cwd=root / folder)
            self.assertOk(again)
            self.assertRegex(again.err, r"\A +Finished dev in [0-9.]+s, isolated\n\Z")

        # An edit in the library: compiled again there, the application linked again, and nothing
        # configured or installed.
        tool = self.program(root, "tool").stat().st_mtime_ns
        touch_later(
            root / "greet" / "src" / "greet.cpp",
            '#include "greet/greet.hpp"\nint greet::value() { return 5000; }\n',
        )
        edited = self.mud("run", "-p", "app", cwd=root)
        self.assertRuns(edited, "app 5000 42\n")
        self.assertNotIn("Configuring ", edited.err)
        self.assertNotIn("main.cpp", edited.err)
        self.assertIn("greet.cpp", edited.err)
        self.assertEqual(self.program(root, "tool").stat().st_mtime_ns, tool)

    def test_a_member_from_its_folder_and_from_the_root(self):
        root = self.workspace()
        app = root / "apps" / "app"
        built = self.mud("build", cwd=app / "src")
        self.assertOk(built)
        self.assertIn("    Building app v0.1.0 (dev)\n", built.err)
        # The member and the library it uses, not that library's tests, nor other members.
        self.assertEqual(self.programs(root), {"app", "test_app_starts"})
        self.assertTrue((root / "mud.lock").is_file())
        self.assertFalse((app / "mud.lock").exists())
        self.assertFalse((app / ".mud").exists())
        # Configured once for every member: another one is only built.
        other = self.mud("build", "-p", "tool", cwd=root)
        self.assertOk(other)
        self.assertNotIn("Configuring ", other.err)
        self.assertEqual(self.programs(root), {"app", "test_app_starts", "tool"})
        # From anywhere in the workspace, and repeated.
        both = self.mud("build", "--package=greet", "-p", "tool", cwd=app)
        self.assertOk(both)
        self.assertIn("    Building greet, tool (dev)\n", both.err)
        self.assertIn("test_greet_value", self.programs(root))

    def test_run(self):
        root = self.workspace()
        # A virtual workspace has no executable of its own.
        none = self.mud("run", cwd=root)
        self.assertExit(none, 2)
        _, help_line = self.assertErrorFormat(none, require_help=True)
        self.assertIn("-p", help_line)
        self.assertIn("app, greet, tool", help_line)
        self.assertRuns(self.mud("run", "-p", "tool", cwd=root), "tool\n")
        self.assertRuns(self.mud("run", cwd=root / "apps" / "app"), "app 1042 42\n")
        self.assertExit(self.mud("run", "-p", "tool", "-p", "app", cwd=root), 2)
        library = self.mud("run", cwd=root / "greet")
        self.assertExit(library, 2)
        self.assertIn("`greet` has no executable", library.err)

    def test_test(self):
        root = self.workspace()
        every = self.mud("test", cwd=root)
        self.assertOk(every)
        self.assertStatusLine(every, "Testing")
        self.assertIn("2 tests", every.err)
        self.assertIn("greet_value", every.out)
        self.assertIn("app_starts", every.out)
        # A member's own; and one by name, which another member's is not.
        own = self.mud("test", cwd=root / "apps" / "app")
        self.assertOk(own)
        self.assertIn("app_starts", own.out)
        self.assertNotIn("greet_value", own.out)
        self.assertOk(self.mud("test", "greet_value", "-p", "greet", cwd=root))
        self.assertExit(self.mud("test", "greet_value", "-p", "app", cwd=root), 2)
        untested = self.mud("test", cwd=root / "apps" / "tool")
        self.assertOk(untested)
        self.assertIn("Testing no tests", untested.err)

    def test_the_tests_a_members_script_adds(self):
        root = self.workspace()
        (root / "greet" / "build.cmake").write_text(
            "add_test(NAME extra COMMAND ${CMAKE_COMMAND} -E false)\n", encoding="utf-8"
        )
        # A member with no other tests.
        (root / "apps" / "tool" / "build.cmake").write_text(
            "add_test(NAME tool_extra COMMAND ${CMAKE_COMMAND} -E true)\n", encoding="utf-8"
        )
        for args, folder in (((), "."), (("-p", "greet"), "."), ((), "greet"),
                             (("-p", "tool", "-p", "greet"), "."), (("extra",), "greet")):
            failed = self.mud("test", *args, cwd=root / folder)
            self.assertExit(failed, 1)
            self.assertIn("extra", failed.out, msg=repr(failed))
        # As many as there are, and no other member's.
        greet = self.mud("test", cwd=root / "greet")
        self.assertIn("Testing 2 tests\n", greet.err)
        self.assertIn("greet_value", greet.out)
        self.assertNotIn("app_starts", greet.out)
        self.assertNotIn("tool_extra", greet.out)
        tool = self.mud("test", cwd=root / "apps" / "tool")
        self.assertOk(tool)
        self.assertIn("Testing 1 test\n", tool.err)
        self.assertIn("tool_extra", tool.out)
        self.assertOk(self.mud("test", "-p", "app", cwd=root))
        self.assertOk(self.mud("test", "greet_value", cwd=root / "greet"))
        other = self.mud("test", "extra", "-p", "app", cwd=root)
        self.assertExit(other, 2)
        self.assertIn("package `app` has no test named `extra`", other.err)

    def test_clean_from_a_member(self):
        root = self.workspace()
        self.assertOk(self.mud("build", cwd=root))
        # Whatever the state of the manifests.
        (root / "apps" / "app" / "mud.toml").write_text("not TOML\n", encoding="utf-8")
        self.assertOk(self.mud("clean", cwd=root / "greet"))
        self.assertFalse((root / ".mud" / "build").exists())
        self.assertFalse((root / "compile_commands.json").exists())

    def test_the_root_is_a_member_when_it_is_a_package(self):
        root = self.make_project(
            "suite",
            {
                "mud.toml": '[workspace]\nmembers = ["parts/*"]\nexclude = ["parts/old"]\n\n'
                '[package]\nname = "suite"\nversion = "1.0.0"\n\n'
                # The members' sources are not the root's, whatever its globs say.
                '[lib]\nsources = ["**/*.c"]\n\n'
                '[dependencies]\npart = { path = "parts/part" }\n',
                "src/main.cpp": '#include <cstdio>\nextern "C" int own(void);\nint part();\n'
                'int main() { std::printf("%d %d\\n", own(), part()); return 0; }\n',
                "src/own.c": "int own(void) { return 7; }\n",
                "parts/part/mud.toml": '[package]\nname = "part"\nversion = "1.0.0"\n',
                "parts/part/src/part.cpp": 'extern "C" int inner(void);\n'
                "int part() { return inner(); }\n",
                "parts/part/src/inner.c": "int inner(void) { return 8; }\n",
                "parts/old/mud.toml": "not valid TOML, and not read\n",
                "parts/README/notes.txt": "a folder without a mud.toml\n",
            },
        )
        self.assertRuns(self.mud("run", cwd=root), "7 8\n")
        built = self.mud("build", "--release", cwd=root)
        self.assertOk(built)
        self.assertIn(" Configuring workspace suite (release)\n", built.err)
        self.assertIn("    Building workspace suite (release)\n", built.err)

    def test_each_member_keeps_its_settings(self):
        def member(name, cpp, build, script=""):
            return {
                f"{name}/mud.toml": f'[package]\nname = "{name}"\nversion = "2.0.0"\ncpp = {cpp}\n'
                f"\n[build]\n{build}\n",
                f"{name}/src/main.cpp": "#include <cstdio>\n"
                "#ifdef _MSVC_LANG\n#define STANDARD _MSVC_LANG\n"
                "#else\n#define STANDARD __cplusplus\n#endif\n"
                "#ifdef OWN\nconst int own = OWN;\n#else\nconst int own = 0;\n#endif\n"
                "#ifdef SCRIPT\nconst char* script = SCRIPT;\n"
                '#else\nconst char* script = "none";\n#endif\n'
                "#ifdef FOLDER\nconst int folder = 1;\n#else\nconst int folder = 0;\n#endif\n"
                "int main() {\n"
                '  std::printf("%d %d %s %d\\n", STANDARD >= 202002L, own, script, folder);\n}\n',
                **({f"{name}/build.cmake": script} if script else {}),
            }

        root = self.make_project(
            "settings",
            {
                "mud.toml": '[workspace]\nmembers = ["old", "new"]\n',
                **member(
                    "new",
                    20,
                    'defines = ["OWN=5"]',
                    'file(READ "${MUD_PROJECT_DIR}/name.txt" text)\n'
                    'foreach(target IN LISTS MUD_BINS)\n'
                    '  target_compile_definitions(${target} PRIVATE "SCRIPT=\\"${text}\\"")\n'
                    "endforeach()\n"
                    # What a script sets for its whole folder stays in the member.
                    "add_compile_definitions(FOLDER)\n",
                ),
                "new/name.txt": "read",
                **member("old", 17, 'warnings = "all"'),
            },
        )
        self.assertOk(self.mud("build", cwd=root))
        self.assertRuns(self.mud("run", "-p", "old", cwd=root), "0 0 none 0\n")
        out = self.mud("run", "-p", "new", cwd=root)
        self.assertRuns(out, "1 5 read 1\n")

    def test_a_new_member_is_found(self):
        root = self.workspace()
        self.assertOk(self.mud("build", cwd=root))
        self.make_project(
            "workspace/apps/more",
            {
                "mud.toml": '[package]\nname = "more"\nversion = "0.1.0"\n\n'
                '[dev-dependencies]\ngreet = { path = "../../greet" }\n',
                "src/main.cpp": "int main() { return 0; }\n",
                "tests/more_test.cpp": '#include "greet/greet.hpp"\n'
                "int main() { return greet::value() > 0 ? 0 : 1; }\n",
            },
        )
        self.assertOk(self.mud("test", "more_test", cwd=root))
        self.assertIn("more", self.programs(root))


    def test_what_a_member_changes_is_noticed(self):
        """The fast path of a build knows every member, whichever is built."""
        root = self.workspace()
        self.assertOk(self.mud("build", cwd=root))
        greet = root / "greet"

        def configures(*args, cwd=root):
            built = self.mud("build", *args, cwd=cwd)
            self.assertOk(built)
            return "Configuring " in built.err

        self.assertFalse(configures())
        manifest = (greet / "mud.toml").read_text(encoding="utf-8")
        (greet / "mud.toml").write_text(manifest + '\n[build]\nwarnings = "all"\n', encoding="utf-8")
        self.assertTrue(configures("-p", "tool"))
        self.assertFalse(configures())
        (greet / "src" / "more.cpp").write_text("int more() { return 1; }\n", encoding="utf-8")
        self.assertTrue(configures(cwd=root / "apps" / "tool"))
        self.assertFalse(configures())
        (greet / "build.cmake").write_text("message(STATUS more)\n", encoding="utf-8")
        self.assertTrue(configures())
        self.assertFalse(configures())
        (greet / "src" / "more.cpp").unlink()
        self.assertTrue(configures())

    def test_a_header_of_a_library_that_only_another_member_has(self):
        root = self.workspace()
        (root / "apps" / "tool" / "src" / "main.cpp").write_text(
            '#include "basic-leaf/leaf.hpp"\nint main() { return 0; }\n', encoding="utf-8"
        )
        failed = self.mud("build", "-p", "tool", cwd=root)
        self.assertExit(failed, 1)
        self.assertIn("building `tool` failed", failed.err)
        self.assertIn("belongs to `basic-leaf`: mud add basic-leaf -p tool\n", failed.err)
        # At the root every member is built, and the help is about the one that failed.
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 1)
        self.assertIn("belongs to `basic-leaf`: mud add basic-leaf -p tool\n", failed.err)


    def test_a_header_of_another_member(self):
        root = self.workspace()
        main = root / "apps" / "tool" / "src" / "main.cpp"
        (root / "greet" / "include" / "greet" / "made.h.in").write_text("#define MADE 1\n", encoding="utf-8")
        for header in ("greet/greet.hpp", "greet/made.h"):
            main.write_text(f"#include <{header}>\nint main() {{ return 0; }}\n", encoding="utf-8")
            failed = self.mud("build", cwd=root)
            self.assertExit(failed, 1)
            self.assertIn(f"help: `{header}` belongs to `greet`, a member of this workspace: mud add greet -p tool\n",
                          failed.err)
        self.assertOk(self.mud("add", "greet", "-p", "tool", cwd=root))
        self.assertOk(self.mud("build", cwd=root))

    def test_what_cmake_does_for_one_member(self):
        """Files compiled as one in `render` only: those of `core` cannot be. Flags reach every member."""
        def library(name):
            return {
                f"{name}/mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n',
                f"{name}/src/one.cpp": "static int count = 1;\nint one_" + name + "() { return count; }\n",
                f"{name}/src/two.cpp": "static int count = 2;\nint two_" + name + "() { return count; }\n",
            }

        root = self.make_project("switches", {
            "mud.toml": '[workspace]\nmembers = ["core", "render"]\n', **library("core"), **library("render"),
            "render/src/two.cpp": "static int number = 2;\nint two_render() { return number; }\n",
        })
        manifest = root / "render" / "mud.toml"
        plain = manifest.read_text(encoding="utf-8")
        manifest.write_text(plain + "\n[cmake]\noptions = { CMAKE_UNITY_BUILD = true }\n", encoding="utf-8")
        built = self.mud("build", cwd=root)
        self.assertOk(built)
        self.assertEqual(warnings(built), [])
        self.assertFalse([path for path in (root / ".mud" / "build" / "dev" / "member-core").rglob("unity_*")])
        self.assertTrue([path for path in (root / ".mud" / "build" / "dev" / "member-render").rglob("unity_*")])

        flags = "/EHsc -DSEEN" if sys.platform == "win32" else "-DSEEN"
        manifest.write_text(plain + f'\n[cmake]\noptions = {{ CMAKE_CXX_FLAGS = "{flags}" }}\n', encoding="utf-8")
        built = self.mud("build", cwd=root)
        self.assertOk(built)
        self.assertEqual(len(warnings(built)), 1, msg=repr(built))
        self.assertIn("`render` sets CMAKE_CXX_FLAGS in its [cmake] options, and every member is compiled with it",
                      warnings(built)[0])
        self.assertEqual(warnings(self.mud("build", cwd=root)), [])


class Dependencies(WorkspaceTestCase):
    def test_add_and_remove(self):
        root = self.workspace()
        tool = root / "apps" / "tool"
        none = self.mud("add", "basic-leaf", cwd=root)
        self.assertExit(none, 2)
        self.assertIn("-p <member>", none.err)

        added = self.mud("add", "basic-leaf", cwd=tool)
        self.assertOk(added)
        self.assertIn('basic-leaf = "1.0.0"', (tool / "mud.toml").read_text(encoding="utf-8"))
        self.assertTrue((root / "mud.lock").is_file())
        self.assertFalse((tool / "mud.lock").exists())
        # A member by its name: no source to give, and nothing to pin.
        lock = (root / "mud.lock").read_bytes()
        self.assertOk(self.mud("add", "greet", "-p", "tool", cwd=root))
        self.assertIn(
            'greet = { path = "../../greet" }', (tool / "mud.toml").read_text(encoding="utf-8")
        )
        self.assertEqual((root / "mud.lock").read_bytes(), lock)
        again = self.mud("add", "greet", "basic-leaf", "-p", "tool", cwd=root)
        self.assertOk(again)
        self.assertIn("Keeping greet (../../greet) in dependencies, basic-leaf 1.0.0 in dependencies", again.err)
        self.assertOk(self.mud("build", cwd=root))

        # Still pinned while another member has it.
        self.assertOk(self.mud("remove", "basic-leaf", "greet", "-p", "tool", cwd=root))
        self.assertNotIn("basic-leaf", (tool / "mud.toml").read_text(encoding="utf-8"))
        self.assertEqual((root / "mud.lock").read_bytes(), lock)
        self.assertOk(self.mud("remove", "greet", cwd=root / "apps" / "app"))
        self.assertOk(self.mud("remove", "basic-leaf", cwd=root / "apps" / "app"))
        self.assertOk(self.mud("remove", "basic-leaf", cwd=root / "greet"))
        self.assertFalse((root / "mud.lock").exists())

    def test_a_member_without_a_library_is_not_added(self):
        root = self.workspace()
        manifest = root / "greet" / "mud.toml"
        before = manifest.read_bytes()
        added = self.mud("add", "tool", "-p", "greet", cwd=root)
        self.assertExit(added, 2)
        message, help_line = self.assertErrorFormat(added, require_help=True)
        self.assertIn("`greet` depends on `tool`, a member without a library", message)
        self.assertIn("name `bin_tool` in the build.cmake of `greet`", help_line)
        self.assertEqual(manifest.read_bytes(), before)

    def test_an_entry_that_would_disagree_is_not_added(self):
        root = self.workspace()
        tool = root / "apps" / "tool" / "mud.toml"
        before = tool.read_bytes()
        url = (self.tmp / "libs" / "basic-leaf").as_uri()
        added = self.mud("add", "basic-leaf", "--git", url, "--tag", "v1", "-p", "tool", cwd=root)
        self.assertExit(added, 2)
        self.assertIn("in different ways", added.err)
        self.assertEqual(tool.read_bytes(), before)

    def test_an_entry_takes_the_settings_that_another_member_has(self):
        root = self.workspace()
        entry = ('basic-leaf = { version = "1.0", profiles = ["dev"], options = { LEAF_WORD = "a b", LEAF_MORE = true }, '
                 'targets = ["basic-leaf::basic-leaf"] }')
        for name, old in (("greet", 'basic-leaf = "1.0"'), ("apps/app", 'basic-leaf = "1.0"')):
            path = root / name / "mud.toml"
            text = path.read_text(encoding="utf-8")
            self.assertEqual(text.count(old), 1, msg=text)
            path.write_text(text.replace(old, entry), encoding="utf-8")
        added = self.mud("add", "basic-leaf", "-p", "tool", cwd=root)
        self.assertOk(added)
        self.assertRegex(added.err, r"Adding basic-leaf 1\.0\.0 to dependencies, with the settings that `(app|greet)` has\n")
        # But for the builds that have it, which each member says for itself.
        self.assertIn('basic-leaf = { version = "1.0.0", options = { LEAF_MORE = true, LEAF_WORD = "a b" }, '
                      'targets = [ "basic-leaf::basic-leaf" ] }\n',
                      (root / "apps/tool/mud.toml").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", "-p", "tool", cwd=root))

    def test_members_that_ask_differently_are_settled_at_the_root(self):
        root = self.workspace()
        self._copy_lib("basic-leaf", self.tmp / "fork")
        app = root / "apps" / "app" / "mud.toml"
        app.write_text(
            app.read_text(encoding="utf-8").replace(
                'basic-leaf = "1.0"', 'basic-leaf = { path = "../../../fork" }'
            ),
            encoding="utf-8",
        )
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 2)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`app` and `greet` ask for `basic-leaf` in different ways", message)
        self.assertIn("[overrides]", help_line)
        # One of the two can be taken out, and the other's pin stays.
        before = app.read_text(encoding="utf-8")
        self.assertOk(self.mud("remove", "basic-leaf", "-p", "app", cwd=root))
        self.assertNotIn("basic-leaf", app.read_text(encoding="utf-8"))
        self.assertOk(self.mud("update", cwd=root))
        app.write_text(before, encoding="utf-8")
        with (root / "mud.toml").open("a", encoding="utf-8") as file:
            file.write('\n[overrides]\nbasic-leaf = { path = "../fork" }\n')
        settled = self.mud("build", cwd=root / "apps" / "app")
        self.assertOk(settled)
        self.assertNotIn("nothing in the dependency graph uses it", settled.err)
        self.assertIn('"path+../fork"', (root / "mud.lock").read_text(encoding="utf-8"))
        self.assertEqual(len(self.entries("basic-leaf")), 1)

    def test_update_pins_for_every_member(self):
        root = self.workspace()
        updated = self.mud("update", cwd=root / "apps" / "tool")
        self.assertOk(updated)
        self.assertIn("basic-leaf", (root / "mud.lock").read_text(encoding="utf-8"))
        self.assertEqual(list(root.glob("*/**/mud.lock")), [])

    def test_a_lockfile_in_a_member_is_not_used(self):
        root = self.workspace()
        (root / "greet" / "mud.lock").write_text("not a lockfile\n", encoding="utf-8")
        built = self.mud("build", cwd=root)
        self.assertOk(built)
        self.assertEqual(len(warnings(built)), 1, msg=repr(built))
        self.assertIn("greet/mud.lock is not used", warnings(built)[0])
        self.assertEqual(warnings(self.mud("build", cwd=root)), [])

    def test_a_folder_outside_the_workspace_is_a_store_entry(self):
        root = self.workspace()
        self.make_project(
            "near",
            {
                "mud.toml": '[package]\nname = "near"\nversion = "1.0.0"\n',
                "include/near.hpp": "#pragma once\nint near_value();\n",
                "src/near.cpp": '#include "near.hpp"\nint near_value() { return 3; }\n',
            },
        )
        tool = root / "apps" / "tool"
        self.assertOk(self.mud("add", "near", "--path", self.tmp / "near", cwd=tool))
        self.assertIn(
            'near = { path = "../../../near" }', (tool / "mud.toml").read_text(encoding="utf-8")
        )
        self.assertIn('"path+../near"', (root / "mud.lock").read_text(encoding="utf-8"))
        self.assertOk(self.mud("build", cwd=root))
        self.assertEqual(len(self.entries("near")), 1)

    def test_a_member_used_from_another_repository(self):
        self.workspace()
        repo = self.tmp / "workspace"
        self._git(repo, "init", "--quiet")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "one")
        rev = self._git(repo, "rev-parse", "HEAD")
        source = f'git = "{repo.as_uri()}", rev = "{rev}"'

        def user(entry):
            return self.make_project(
                "user",
                {
                    "mud.toml": '[package]\nname = "user"\nversion = "0.1.0"\n\n'
                    f"[dependencies]\ngreet = {{ {entry} }}\n",
                    "src/main.cpp": '#include "greet/greet.hpp"\n#include <cstdio>\n'
                    'int main() { std::printf("%d\\n", greet::value()); return 0; }\n',
                },
            )

        whole = self.mud("build", cwd=user(source))
        self.assertExit(whole, 1)
        _, help_line = self.assertErrorFormat(whole, require_help=True)
        self.assertIn("subdir", help_line)
        self.assertRuns(self.mud("run", cwd=user(source + ', subdir = "greet"')), "1042\n")

    def test_a_store_package_with_the_name_of_a_member(self):
        leaf, leaf_rev = self.lib_repo("basic-leaf")
        mid, mid_rev = self.lib_repo("basic-mid")
        self.registry(
            {
                "basic-leaf": {"version": "1.0.0", "git": leaf, "tag": "v1", "rev": leaf_rev},
                "basic-mid": {"version": "1.0.0", "git": mid, "tag": "v1", "rev": mid_rev},
            }
        )
        root = self.make_project(
            "names",
            {
                "mud.toml": '[workspace]\nmembers = ["*"]\n',
                "basic-leaf/mud.toml": '[package]\nname = "basic-leaf"\nversion = "2.0.0"\n',
                "basic-leaf/src/own.cpp": "int own() { return 1; }\n",
                "app/mud.toml": '[package]\nname = "app"\nversion = "1.0.0"\n\n'
                '[dependencies]\nbasic-mid = "1.0"\n',
                "app/src/main.cpp": "int main() { return 0; }\n",
            },
        )
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 1)
        message, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`basic-mid` needs a package called `basic-leaf`", message)

    def test_tree_and_status(self):
        root = self.workspace()
        self.assertOk(self.mud("build", cwd=root))
        every = self.mud("tree", cwd=root)
        self.assertRuns(
            every,
            "app v0.1.0\n"
            "  basic-leaf 1.0.0\n"
            "  greet v0.1.0 (member)\n"
            "    basic-leaf 1.0.0\n"
            "\n"
            "greet v0.1.0\n"
            "  basic-leaf 1.0.0\n"
            "\n"
            "tool v0.1.0\n",
        )
        self.assertRuns(self.mud("tree", cwd=root / "greet"), "greet v0.1.0\n  basic-leaf 1.0.0\n")
        why = self.mud("tree", "--why", "basic-leaf", cwd=root / "apps" / "app")
        self.assertRuns(
            why,
            "app v0.1.0 -> basic-leaf 1.0.0\n"
            "app v0.1.0 -> greet v0.1.0 (member) -> basic-leaf 1.0.0\n",
        )
        status = self.mud("status", cwd=root / "apps" / "app")
        self.assertOk(status)
        self.assertIn("this workspace: greet", status.out)
        self.assertIn("mud store 1.0.0, isolated", status.out)
        self.assertIn("basic-leaf", self.mud("status", cwd=root).out)
        self.assertNotIn("basic-leaf", self.mud("status", cwd=root / "apps" / "tool").out)
        info = self.mud("info", "basic-leaf", cwd=root / "greet")
        self.assertOk(info)
        self.assertIn("1.0.0, in ../mud.lock", info.out)


class Errors(WorkspaceTestCase):
    def refused(self, fixture, *args, cwd="."):
        root = self.project(fixture)
        failed = self.mud(*(args or ("build",)), cwd=root / cwd)
        self.assertExit(failed, 2)
        self.assertFalse((root / ".mud" / "build").exists())
        return self.assertErrorFormat(failed, require_help=True)

    def test_a_workspace_in_a_member(self):
        message, help_line = self.refused("workspace-nested")
        self.assertIn("two/mud.toml: ", message)
        self.assertIn("[workspace]", message)
        self.assertIn('exclude = ["two"]', help_line)

    def test_overrides_in_a_member(self):
        message, help_line = self.refused("workspace-overrides", cwd="one")
        self.assertIn("two/mud.toml: ", message)
        self.assertIn("[overrides]", message)
        self.assertIn("root", help_line)

    def test_a_wrapped_member(self):
        message, _ = self.refused("workspace-wrapped")
        self.assertIn("two/mud.toml: ", message)
        self.assertIn("CMakeLists.txt", message)

    def test_two_targets_of_one_name(self):
        message, _ = self.refused("workspace-same-target")
        self.assertIn("`one` and `two`", message)
        self.assertIn("executable `one`", message)

    def test_a_package_that_is_no_member_is_a_project_of_its_own(self):
        root = self.project("workspace-stray")
        self.assertRuns(self.mud("run", cwd=root / "two"), "two, on its own\n")
        self.assertTrue((root / "two" / ".mud").is_dir())
        self.assertFalse((root / ".mud").exists())
        self.assertOk(self.mud("build", cwd=root))
        self.assertEqual(self.programs(root), {"one"})
        stray = self.mud("build", "-p", "two", cwd=root)
        self.assertExit(stray, 2)
        _, help_line = self.assertErrorFormat(stray, require_help=True)
        self.assertIn("its members: one", help_line)
        # The name of a member means that member, and only in its workspace.
        outside = self.mud("add", "one", cwd=root / "two")
        self.assertExit(outside, 2)
        self.assertIn("`one` is a member of the workspace in ", outside.err)
        self.assertIn("add `two` to `members` in ", outside.err)
        # A name that is near one is guessed, as a command or a flag is.
        self.assertIn("did you mean `one`? If not, ", self.mud("run", "-p", "onr", cwd=root).err)
        self.assertIn("did you mean `--package`?", self.mud("run", "--pakage", "one", cwd=root).err)

    def test_a_member_that_was_renamed_leaves_nothing_in_the_lockfile(self):
        root = self.workspace()
        lock = (root / "mud.lock").read_bytes() if (root / "mud.lock").exists() else None
        (root / "greet").rename(root / "hello")
        for path in (root / "hello" / "mud.toml", root / "mud.toml"):
            path.write_text(path.read_text(encoding="utf-8").replace('"greet"', '"hello"'), encoding="utf-8")
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 2)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("apps/app/mud.toml: `greet` is to be in greet, a folder that does not exist", message)
        self.assertIn('hello = { path = "../../hello" }', help_line)
        self.assertEqual((root / "mud.lock").read_bytes() if (root / "mud.lock").exists() else None, lock)

    def test_a_member_without_a_folder(self):
        root = self.project("workspace-stray")
        (root / "mud.toml").write_text('[workspace]\nmembers = ["one", "three"]\n')
        failed = self.mud("build", cwd=root)
        self.assertExit(failed, 2)
        self.assertIn("`three`, which is not a folder with a mud.toml", failed.err)

    def test_the_flag_outside_a_workspace(self):
        failed = self.mud("build", "-p", "app", cwd=self.project("exe-only"))
        self.assertExit(failed, 2)
        self.assertErrorFormat(failed, require_help=True)
