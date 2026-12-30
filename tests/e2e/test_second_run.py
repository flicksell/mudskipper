"""End-to-end tests that run each command again in a project that has moved a library to mud: what
one command leaves in `.mud/`, the next has to take (generated-cmake.md, "The `.mud` folder";
wrapped.md, "A library only the store needs")."""

import os
import unittest

from mudtest import MudTestCase, contents, is_link

CMAKE = """\
cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
enable_testing()
find_package(PkgConfig REQUIRED)
pkg_check_modules(FINCH REQUIRED {kind}{module})
add_executable(app main.cpp)
{link}
add_test(NAME says COMMAND app)
"""
WAYS = {
    "target": CMAKE.format(kind="IMPORTED_TARGET ", module="finch",
                           link="target_link_libraries(app PRIVATE PkgConfig::FINCH)"),
    "variables": CMAKE.format(kind="", module="finch-private", link=(
        "target_link_libraries(app PRIVATE ${FINCH_LIBRARIES})\n"
        "target_include_directories(app PRIVATE ${FINCH_INCLUDE_DIRS})")),
}
MAIN = ("#include <finch.h>\n#include <cstdio>\n"
        "int main() { std::printf(\"%d\\n\", finch_origin()); return finch_origin() == 66 ? 0 : 1; }\n")


@unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
class SecondRun(MudTestCase):
    def setUp(self):
        super().setUp()
        index = {}
        for name, lib in (("tern", "mv-tern"), ("finch", "mv-finch"), ("leaf", "basic-leaf")):
            url, rev = self.lib_repo(lib)
            index[name] = {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}
        self.registry(index)

    def moved(self, name, cmake):
        """A project that builds with finch moved to mud. The store's finch names the store's tern,
        which the project did not move, by `-ltern`."""
        project = self.make_project(name, {"CMakeLists.txt": cmake, "main.cpp": MAIN})
        self.assertOk(self.mud("add", "finch", cwd=project))
        self.assertOk(self.mud("build", cwd=project))
        self.assertTrue(self.copies(project), msg="tern has no name of mud's own here")
        return project

    def copies(self, project, profile="dev"):
        return sorted((project / ".mud" / "pc" / profile / "lib").glob("*"))

    def twice(self, project, *command):
        """Runs `command` two times; both have to work. Returns the second."""
        for number in ("first", "second"):
            with self.subTest(project=project.name, command=" ".join(command), run=number):
                ran = self.mud(*command, cwd=project)
                self.assertOk(ran)
        return ran

    def every_command(self, way):
        project = self.moved(way, WAYS[way])
        self.twice(project, "build")
        status = self.twice(project, "status")
        self.assertIn("mud store 1.0.0, isolated", status.out)
        self.twice(project, "tree")
        self.twice(project, "test")
        self.assertEqual(self.twice(project, "run").out, "66\n")
        self.twice(project, "build", "--release")
        self.assertTrue(self.copies(project, "release"))
        # Another library, with tern still under mud's own name; then tern itself.
        for added in ("leaf", "tern"):
            self.assertOk(self.mud("add", added, cwd=project))
            self.twice(project, "build")
            self.assertOk(self.mud("status", cwd=project))
        for removed in ("tern", "leaf"):
            self.assertOk(self.mud("remove", removed, cwd=project))
            self.twice(project, "build")
            self.twice(project, "test")
        self.assertTrue(self.copies(project))
        self.twice(project, "clean")
        self.assertFalse((project / ".mud" / "pc").exists())
        self.assertEqual(self.twice(project, "run").out, "66\n")

    def test_every_command_works_again_with_a_target(self):
        self.every_command("target")

    def test_every_command_works_again_with_what_a_module_calls_private(self):
        self.every_command("variables")

    def test_a_link_where_mud_puts_a_copy_is_refused_and_not_followed(self):
        """Whoever plants it: the copies are files, so that no link there is ever mud's."""
        victim = self.make_project("victim", {"libtheirs.a": "precious\n"})
        project = self.moved("app", WAYS["target"])
        copy, = self.copies(project)
        self.assertFalse(is_link(copy))
        stored, = self.entries("tern")
        before = contents(victim), contents(stored.path)
        links = {
            "elsewhere": (copy, victim / "libtheirs.a"),
            "nowhere": (copy, victim / "missing.a"),
            # Where it could be taken for one of mud's.
            "the store": (copy, stored.path / "lib" / "libtern.a"),
            "a folder": (copy.parent, victim),
        }
        for name, (link, target) in links.items():
            with self.subTest(name):
                if link.is_dir():
                    copy.unlink()
                    link.rmdir()
                else:
                    link.unlink()
                os.symlink(target, link)
                shown = f"`{link.relative_to(project).as_posix()}` in "
                for command in (["build"], ["status"], ["test"], ["remove", "finch"]):
                    refused = self.mud(*command, cwd=project)
                    self.assertExit(refused, 1)
                    self.assertIn(shown, refused.err)
                    self.assertIn("is a symbolic link", refused.err)
                self.assertTrue(is_link(link))
                self.assertOk(self.mud("clean", cwd=project))
                self.assertFalse(os.path.lexists(link))
                self.assertEqual((contents(victim), contents(stored.path)), before)
                self.assertOk(self.mud("build", cwd=project))
                self.assertFalse(is_link(copy))
                self.assertEqual((contents(victim), contents(stored.path)), before)

    def test_a_copy_is_not_the_stores_own_file(self):
        """What a build does to a file in the project's folder does not reach the store."""
        project = self.moved("app", WAYS["target"])
        copy, = self.copies(project)
        stored, = self.entries("tern")
        before = contents(stored.path)
        copy.write_bytes(b"changed")
        self.assertEqual(contents(stored.path), before)

    def test_an_isolated_build_links_what_a_module_calls_private(self):
        project = self.moved("app", WAYS["variables"])
        manifest = project / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace(
            'from-machine = ["*"]\n', ""), encoding="utf-8")
        ran = self.twice(project, "run")
        self.assertEqual(ran.out, "66\n")
        self.assertIn(", isolated", ran.err)


if __name__ == "__main__":
    unittest.main()


class TwoProfiles(MudTestCase):
    def test_going_from_one_profile_to_the_other_configures_nothing(self):
        url, rev = self.lib_repo("alpha")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})
        project = self.make_project("both", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(both C)\nfind_package(alpha CONFIG REQUIRED)\n"
                              "add_executable(both main.c)\ntarget_link_libraries(both PRIVATE alpha::alpha)\n",
            "main.c": '#include "alpha/alpha.h"\nint main(void) { return alpha_value() == 0; }\n'})
        self.assertOk(self.mud("add", "alpha", cwd=project))
        self.assertOk(self.mud("build", cwd=project))
        self.assertOk(self.mud("build", "--release", cwd=project))
        for command in (("build",), ("build", "--release"), ("run",)):
            with self.subTest(" ".join(command)):
                again = self.mud(*command, cwd=project)
                self.assertOk(again)
                self.assertNotIn("onfiguring", again.err + again.out, msg=repr(again))
                self.assertNotIn("Re-running CMake", again.err + again.out, msg=repr(again))
