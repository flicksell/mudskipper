"""End-to-end tests for build, clean, --release, source regeneration, defines, warnings, and build.cmake."""

import json
import os
import shutil
import subprocess
import unittest
from pathlib import Path

import mudtest
from mudtest import MudTestCase


class BuildAndCleanTest(MudTestCase):
    @unittest.skipIf(os.name == "nt", "needs a pseudo-terminal")
    def test_on_a_terminal_each_step_is_written_over_the_one_before(self):
        # mud keeps the build's output, so Ninja no longer sees the terminal (cli.md, "Output").
        import pty
        proj = self.make_project("steps", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(steps C)\n"
                              "add_executable(steps a.c b.c)\n",
            "a.c": "int main(void) { return 0; }\n", "b.c": "int b(void) { return 1; }\n"})
        parent, child = pty.openpty()
        running = subprocess.Popen([str(mudtest.MUD_BINARY), "build"], cwd=str(proj),
                                   env=self.env(), stdin=subprocess.DEVNULL,
                                   stdout=subprocess.DEVNULL, stderr=child)
        os.close(child)
        shown = b""
        try:
            while chunk := os.read(parent, 65536):
                shown += chunk
        except OSError:  # Linux: the last writer closed the terminal
            pass
        os.close(parent)
        self.assertEqual(running.wait(timeout=600), 0, msg=shown)
        self.assertRegex(shown, rb"\r\[1/3\] [^\n]*\r\[2/3\] [^\n]*\r\[3/3\] [^\n]*\r\n")

    def test_build_writes_only_mud_dir_and_compile_commands(self):
        proj = self.project("exe-only")
        before = self.project_entries(proj, ignore_mud=True)

        res = self.mud("build", cwd=proj)
        self.assertOk(res)

        after = self.project_entries(proj, ignore_mud=True)
        self.assertEqual(after - before, {"compile_commands.json"}, msg=f"unexpected entries: {after - before}")
        self.assertTrue((proj / ".mud").is_dir())

        cc_path = proj / "compile_commands.json"
        self.assertTrue(cc_path.is_file())
        entries = json.loads(cc_path.read_text(encoding="utf-8"))
        self.assertIsInstance(entries, list)
        self.assertTrue(entries, msg="compile_commands.json should not be empty")
        self.assertTrue(
            any("main.cpp" in entry.get("file", "") for entry in entries),
            msg=f"expected main.cpp in compile_commands.json: {entries!r}",
        )

    def test_clean_removes_mud_and_compile_commands(self):
        proj = self.project("exe-only")
        before = self.project_entries(proj, ignore_mud=False)

        self.assertOk(self.mud("build", cwd=proj))
        self.assertTrue((proj / ".mud").is_dir())
        self.assertTrue((proj / "compile_commands.json").is_file())

        clean_res = self.mud("clean", cwd=proj)
        self.assertOk(clean_res)
        self.assertStatusLine(clean_res, "Removing")
        self.assertTrue((proj / ".mud").is_dir())
        self.assertEqual(sorted(p.name for p in (proj / ".mud").iterdir()), [".gitignore", "lock"])
        self.assertFalse((proj / "compile_commands.json").exists())
        self.assertEqual(self.project_entries(proj, ignore_mud=False), before | {".mud", ".mud/.gitignore", ".mud/lock"})

        # Building again after clean works.
        self.assertOk(self.mud("build", cwd=proj))
        self.assertTrue((proj / "compile_commands.json").is_file())

    def test_release_profile_build_run_and_test(self):
        proj = self.project("run-behavior")

        dev_res = self.mud("run", "--", "--ndebug", cwd=proj)
        self.assertOk(dev_res)
        self.assertEqual(dev_res.out, "ndebug=0\n", msg=repr(dev_res))

        rel_build = self.mud("build", "--release", cwd=proj)
        self.assertOk(rel_build)
        self.assertTrue((proj / "compile_commands.json").is_file())

        rel_res = self.mud("run", "--release", "--", "--ndebug", cwd=proj)
        self.assertOk(rel_res)
        self.assertEqual(rel_res.out, "ndebug=1\n", msg=repr(rel_res))

        app = self.project("app-lib-test")
        self.assertOk(self.mud("test", "--release", cwd=app))

    def test_new_and_deleted_source_file_picked_up_automatically(self):
        proj = self.project("app-lib-test")

        first = self.mud("run", cwd=proj)
        self.assertOk(first)
        self.assertIn("systems = 1", first.out, msg=repr(first))

        # Add a second self-registering source file under src/ with no manual reconfigure step.
        extra = proj / "src" / "audio.cpp"
        extra.write_text(
            '#include "game/world.hpp"\n'
            "namespace {\n"
            "struct AudioRegistrar {\n"
            '  AudioRegistrar() { game::register_system("audio"); }\n'
            "} audio_registrar;\n"
            "} // namespace\n",
            encoding="utf-8",
        )

        added = self.mud("run", cwd=proj)
        self.assertOk(added)
        self.assertIn("systems = 2", added.out, msg=repr(added))

        # Delete the added source file with no manual step.
        extra.unlink()

        removed = self.mud("run", cwd=proj)
        self.assertOk(removed)
        self.assertIn("systems = 1", removed.out, msg=repr(removed))

    def test_new_and_deleted_test_file_picked_up_automatically(self):
        proj = self.project("exe-only")
        self.assertOk(self.mud("test", cwd=proj))

        tests_dir = proj / "tests"
        tests_dir.mkdir()
        added_test = tests_dir / "added_fail.cpp"
        added_test.write_text("int main() { return 1; }\n", encoding="utf-8")

        fail_res = self.mud("test", cwd=proj)
        self.assertExit(fail_res, 1)

        added_test.unlink()
        self.assertOk(self.mud("test", cwd=proj))

    def test_build_defines_reach_program_and_tests(self):
        proj = self.project("build-defines")

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "feature=1 answer=42\n", msg=repr(run_res))

        self.assertOk(self.mud("test", cwd=proj))

    def test_warnings_as_errors_fails_build(self):
        proj = self.project("warnings-as-errors")

        fail_res = self.mud("build", cwd=proj)
        self.assertExit(fail_res, 1)

        # Turning off warnings-as-errors allows the build and run to succeed.
        (proj / "mud.toml").write_text(
            '[package]\nname = "warn_err"\nversion = "0.1.0"\ncpp = 20\n\n'
            "[build]\nwarnings-as-errors = false\n",
            encoding="utf-8",
        )
        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "warn-err-ran\n", msg=repr(run_res))

        # Setting warnings = "none" with warnings-as-errors = true also succeeds.
        (proj / "mud.toml").write_text(
            '[package]\nname = "warn_err"\nversion = "0.1.0"\ncpp = 20\n\n'
            '[build]\nwarnings = "none"\nwarnings-as-errors = true\n',
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=proj))

    def test_build_cmake_applied_for_dev_and_release(self):
        proj = self.project("build-cmake")

        dev_res = self.mud("run", cwd=proj)
        self.assertOk(dev_res)
        self.assertEqual(
            dev_res.out,
            "from_cmake=1 project_dir=1 bins=1 pkg=cmake_hook ver=0.2.0 profile=dev\n",
            msg=repr(dev_res),
        )

        rel_res = self.mud("run", "--release", cwd=proj)
        self.assertOk(rel_res)
        self.assertEqual(
            rel_res.out,
            "from_cmake=1 project_dir=1 bins=1 pkg=cmake_hook ver=0.2.0 profile=release\n",
            msg=repr(rel_res),
        )

    def test_cmake_custom_script_and_options(self):
        proj = self.make_project(
            "cmake-opts",
            {
                "mud.toml": (
                    '[package]\nname = "cmake_opts"\nversion = "0.1.0"\ncpp = 20\n\n'
                    '[cmake]\nscript = "custom.cmake"\noptions = { MYAPP_ENABLED = true }\n'
                ),
                "custom.cmake": (
                    "if(MYAPP_ENABLED)\n"
                    "  foreach(_t IN LISTS MUD_TARGETS)\n"
                    "    target_compile_definitions(${_t} PRIVATE APP_ENABLED=1)\n"
                    "  endforeach()\n"
                    "endif()\n"
                ),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    "#ifndef APP_ENABLED\n#define APP_ENABLED 0\n#endif\n"
                    'int main() { std::printf("enabled=%d\\n", APP_ENABLED); return 0; }\n'
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "enabled=1\n", msg=repr(res))

    def test_build_from_subdirectory_writes_at_project_root(self):
        proj = self.project("exe-only")
        subdir = proj / "sub" / "nested"
        subdir.mkdir(parents=True)

        self.assertOk(self.mud("build", cwd=subdir))
        self.assertTrue((proj / ".mud").is_dir())
        self.assertTrue((proj / "compile_commands.json").is_file())
        self.assertFalse((subdir / ".mud").exists())
        self.assertFalse((subdir / "compile_commands.json").exists())

    def test_rebuilt_mud_regenerates_with_the_same_version(self):
        # A copy of mud that can be "rebuilt" in place: same path, same version.
        program = self.tmp / "bin" / mudtest.MUD_BINARY.name
        program.parent.mkdir()
        shutil.copy2(mudtest.MUD_BINARY, program)

        def build():
            result = subprocess.run(
                [str(program), "build"], cwd=str(proj), env=self.env(),
                capture_output=True, text=True, timeout=600,
            )
            self.assertEqual(result.returncode, 0, msg=result.stderr)

        proj = self.project("exe-only")
        build()
        generated = proj / ".mud" / "gen" / "CMakeLists.txt"
        wanted = generated.read_text(encoding="utf-8")

        # What an earlier build of mud with the same version wrote, at the time it wrote it, so
        # that neither mud's input hash nor CMake sees anything new.
        stat = generated.stat()
        generated.write_text(wanted + "# written by an older mud\n", encoding="utf-8")
        os.utime(generated, ns=(stat.st_atime_ns, stat.st_mtime_ns))
        build()
        self.assertIn("older mud", generated.read_text(encoding="utf-8"))

        # The program is rebuilt: it writes what it generates again.
        os.utime(program, ns=(program.stat().st_atime_ns, program.stat().st_mtime_ns + 10**9))
        build()
        self.assertEqual(generated.read_text(encoding="utf-8"), wanted)

    def _link(self, target, link):
        try:
            os.symlink(target, link, target_is_directory=Path(target).is_dir())
        except OSError as error:
            self.skipTest(f"cannot make symbolic links here: {error}")

    def _victim(self):
        """Folders outside the project that links in it point at, and what they hold."""
        victim = self.tmp / "victim"
        (victim / "dev").mkdir(parents=True)
        (victim / "dev" / "thesis.txt").write_text("precious\n", encoding="utf-8")
        (victim / "otherproj").mkdir()
        (victim / "otherproj" / "CMakeLists.txt").write_text("project(mine)\n", encoding="utf-8")
        (victim / "shared.toml").write_text("# theirs\n", encoding="utf-8")
        return victim

    def _contents(self, root):
        return {
            path.relative_to(root).as_posix(): path.read_bytes() if path.is_file() else None
            for path in sorted(root.rglob("*"))
        }

    def test_links_in_the_mud_folder_are_refused_and_never_followed(self):
        # A cloned project can commit links under .mud/: building it must not write or delete
        # through them (`.mud/build` emptied victim/dev, `.mud/gen` overwrote another project).
        victim = self._victim()
        before = self._contents(victim)
        cases = {
            ".mud": victim,
            ".mud/build": victim,
            ".mud/build/dev": victim / "dev",
            ".mud/gen": victim / "otherproj",
            ".mud/toolchain": victim / "otherproj",
            ".mud/build/dev/.mud-hook": victim / "dev",
            ".mud/lock": victim / "lockfile",
        }
        for number, (link, target) in enumerate(cases.items()):
            with self.subTest(link=link):
                proj = self.tmp / f"proj{number}"
                shutil.copytree(mudtest.FIXTURES / "exe-only", proj)
                (proj / link).parent.mkdir(parents=True, exist_ok=True)
                self._link(target, proj / link)
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 1)
                message, _ = self.assertErrorFormat(res, require_help=True)
                self.assertIn(f"`{link}` in ", message)
                self.assertIn("is a symbolic link", message)
                self.assertEqual(self._contents(victim), before)
                self.assertFalse((victim / "lockfile").exists())

                # `mud clean` removes the link, not what it points at, and the build then works.
                self.assertOk(self.mud("clean", cwd=proj))
                self.assertEqual(self._contents(victim), before)
                self.assertFalse((proj / link).is_symlink())
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self._contents(victim), before)

    def test_root_files_that_are_links_are_replaced_not_written_through(self):
        victim = self._victim()
        proj = self.project("exe-only")
        (victim / "cc.json").write_text("[]\n", encoding="utf-8")
        before = self._contents(victim)
        self._link(victim / "cc.json", proj / "compile_commands.json")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse((proj / "compile_commands.json").is_symlink())
        self.assertIn("main.cpp", (proj / "compile_commands.json").read_text(encoding="utf-8"))
        self.assertEqual(self._contents(victim), before)

        # `mud remove` writes mud.toml as a new file: the shared one it linked to stays as it was.
        (victim / "shared.toml").write_text(
            (proj / "mud.toml").read_text(encoding="utf-8")
            + '\n[dependencies]\nfoo = { git = "file:///nowhere", rev = "' + "a" * 40 + '" }\n',
            encoding="utf-8",
        )
        before = self._contents(victim)
        (proj / "mud.toml").unlink()
        self._link(victim / "shared.toml", proj / "mud.toml")
        self.assertOk(self.mud("remove", "foo", cwd=proj))
        self.assertFalse((proj / "mud.toml").is_symlink())
        self.assertNotIn("foo", (proj / "mud.toml").read_text(encoding="utf-8"))
        self.assertEqual(self._contents(victim), before)

    def test_a_mud_folder_that_git_tracks_is_warned_about(self):
        proj = self.project("exe-only")
        (proj / ".mud").mkdir()
        (proj / ".mud" / "state.json").write_text("{}\n", encoding="utf-8")
        self._git(proj, "init", "--quiet")
        self._git(proj, "add", "--all")
        self._git(proj, "commit", "--quiet", "--message", "x")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn("warning: git tracks files in .mud/ in this project", res.err)

        shutil.copytree(mudtest.FIXTURES / "exe-only", self.tmp / "untracked")
        (self.tmp / "untracked" / ".gitignore").write_text(".mud/\n", encoding="utf-8")
        self._git(self.tmp / "untracked", "init", "--quiet")
        self._git(self.tmp / "untracked", "add", "--all")
        self._git(self.tmp / "untracked", "commit", "--quiet", "--message", "x")
        self.assertOk(self.mud("build", cwd=self.tmp / "untracked"))
        res = self.mud("build", cwd=self.tmp / "untracked")
        self.assertOk(res)
        self.assertNotIn("warning", res.err)
