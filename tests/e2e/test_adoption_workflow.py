"""The scripts of the Adoption workflow (tests/adoption), on projects small enough for here: each
way a project can end has its row, and only what `mud` does worse than plain CMake is a fault."""

import os
import sys
import unittest
from pathlib import Path
from unittest import mock

import mudtest
from mudtest import REPO, MudTestCase

sys.path.insert(0, str(REPO / "tests" / "adoption"))

import projects  # noqa: E402
import results  # noqa: E402
from test_adoption import CMAKELISTS, CONFIG, MAIN  # noqa: E402


class Rows(unittest.TestCase):
    def row(self, plain, mud, *moves):
        return dict(results.new_row("p", "Linux"), plain=plain, mud=mud, moves=list(moves))

    def test_only_what_mud_does_worse_is_a_fault(self):
        good, bad = results.BUILDS, results.FAILS
        for row, faults in (
            (self.row(good, good, ("z", good)), 0),
            (self.row(good, good, ("z", results.STOPS)), 0),
            (self.row(bad, results.NOT_MEASURED), 0),
            (self.row(bad, bad), 0),
            (results.new_row("p", "Linux"), 0),
            (self.row(good, bad), 1),
            (self.row(good, good, ("z", bad)), 1),
        ):
            with self.subTest(row):
                self.assertEqual(len(results.worse(row)), faults)

    def test_a_job_without_a_result_is_in_the_table(self):
        with mock.patch.object(results, "say"):
            folder = mudtest.tempfile.mkdtemp()
            self.addCleanup(mudtest.shutil.rmtree, folder)
            results.save(self.row(results.BUILDS, results.BUILDS), folder)
        rows = results.merged(folder, [("p", "Linux"), ("q", "Linux")])
        self.assertEqual([row["plain"] for row in rows], [results.BUILDS, results.NOT_MEASURED])
        self.assertIn("| q | Linux | not measured | not measured | - | no result", results.table(rows))


    def test_a_system_on_which_nothing_was_measured_is_no_answer(self):
        rows = [self.row(results.BUILDS, results.BUILDS), dict(self.row(results.FAILS, results.FAILS), system="Windows")]
        self.assertEqual(results.unmeasured(rows, ["Linux"]), [])
        self.assertEqual(results.unmeasured(rows, ["Linux", "Windows", "Darwin"]),
                         ["nothing was measured on Windows", "nothing was measured on Darwin"])


class Projects(MudTestCase):
    def measured(self, cmakelists, cache=None, **spec):
        """The row of a project that finds `custompkg` on this machine."""
        machine = self.tmp / "machine"
        if not machine.exists():
            url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
            self.registry({"basic-find": {"version": "1.0.0", "git": url, "tag": "v1",
                                          "rev": rev, "find": ["custompkg"]}})
            self.make_project("machine", {
                "lib/cmake/custompkg/custompkg-config.cmake": CONFIG,
                "include/basic_find.hpp": "inline int basic_find_value() { return 7; }\n"})
        source = self.tmp / "upstream"
        mudtest.shutil.rmtree(source, ignore_errors=True)
        self.make_project("upstream", {"CMakeLists.txt": cmakelists, "main.cpp": MAIN})
        env = dict(self.env(), CMAKE_PREFIX_PATH=str(machine))
        work = self.tmp / "work"
        mudtest.shutil.rmtree(work, ignore_errors=True)
        work.mkdir()
        row = results.new_row("small", projects.SYSTEM)
        spec = {projects.PLATFORM: [], "add": "basic-find", **spec}
        with mock.patch.dict(os.environ, env), \
                mock.patch.dict(projects.PROJECTS, {"small": spec}), \
                mock.patch.object(projects, "fetch", lambda _, to: mudtest.shutil.copytree(source, to)), \
                mock.patch("builtins.print"):
            projects.measure("small", Path(mudtest.MUD_BINARY), work, cache, row)
        return row

    def test_a_project_that_builds_and_moves(self):
        cache = self.tmp / "cache"
        row = self.measured(CMAKELISTS, cache)
        self.assertEqual((row["plain"], row["mud"], row["moves"]),
                         ("builds", "builds", [("basic-find", "builds")]), msg=row)
        self.assertEqual(row["notes"], [])
        # Plain CMake is remembered while mud builds, and asked again when it does not.
        row = self.measured(CMAKELISTS, cache)
        self.assertIn("plain CMake measured in run", row["notes"][0])
        self.assertNotIn("plain", row["times"])
        broken = CMAKELISTS + 'message(FATAL_ERROR "no")\n'
        row = self.measured(broken, cache)
        self.assertEqual((row["plain"], row["mud"]), ("fails", "fails"), msg=row)
        self.assertEqual(results.worse(row), [])

    def test_a_project_that_mud_alone_does_not_build(self):
        # A hook is there with mud only.
        row = self.measured(CMAKELISTS + 'if(MUD_PROFILE)\n  message(FATAL_ERROR "mud")\nendif()\n')
        self.assertEqual((row["plain"], row["mud"], row["moves"]), ("builds", "fails", []), msg=row)
        self.assertEqual(len(results.worse(row)), 1)

    def test_a_move_that_does_not_fit_stops_with_the_way_back(self):
        row = self.measured(CMAKELISTS + "if(NOT TARGET custompkg::custompkg)\nendif()\n"
                            "get_target_property(folder custompkg::custompkg INTERFACE_INCLUDE_DIRECTORIES)\n"
                            'if(NOT folder MATCHES "machine")\n  message(FATAL_ERROR "not the machine\'s")\nendif()\n')
        self.assertEqual((row["mud"], row["moves"]),
                         ("builds", [("basic-find", "stops with the way back")]), msg=row)
        self.assertEqual(results.worse(row), [])

    def test_a_command_that_does_not_end_is_stopped(self):
        with mock.patch.object(projects, "LIMIT", 1), mock.patch("builtins.print"):
            code, output, seconds = projects.run(
                [sys.executable, "-c", "import time; print('so far', flush=True); time.sleep(60)"], self.tmp)
        self.assertEqual(code, 124)
        self.assertIn("so far", output)
        self.assertIn("error: not done after", projects.last_error(output))
        self.assertLess(seconds, 30)

    def test_the_options_the_project_needs(self):
        needs = CMAKELISTS + 'option(EXTRA "" ON)\nif(EXTRA)\n  message(FATAL_ERROR "no extra")\nendif()\n'
        row = self.measured(needs, options={projects.PLATFORM: {"EXTRA": False}})
        self.assertEqual((row["plain"], row["mud"]), ("builds", "builds"), msg=row)
        self.assertIn("mud.toml written by hand", row["notes"][0])


if __name__ == "__main__":
    unittest.main()
