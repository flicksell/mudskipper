#!/usr/bin/env python3
"""Unit tests of the sweep's classifier, planner and reports: python3 tests/sweep/test_run.py"""

import json
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import run  # noqa: E402

NAMES = {"zlib": "zlib", "ogg": "libogg", "libogg": "libogg", "inih": "inih"}

# Saved error texts (errors/<file>) and what they are: class, and what the detail names.
CASES = {
    "index-find.txt": ("index", "Luv"),
    "index-fetch.txt": ("index", "PPQSort"),
    "in-index-again.txt": ("mud", "inih"),
    "system-package.txt": ("system", "X11"),
    "tool.txt": ("system", "flex"),
    "program.txt": ("system", "gperf"),
    "tool-module.txt": ("system", "Gettext"),
    "before-project.txt": ("mud", "before project()"),
    "dependency-failed.txt": ("mud", "sdl2"),
    "dependency-broken-package.txt": ("mud", "inih"),
    "pkg-config.txt": ("index", "libgcrypt"),
    "could-not-find-tool.txt": ("system", "BISON"),
    "could-not-find-index.txt": ("mud", "libogg"),
    "could-not-find-other.txt": ("index", "Capnp"),
    "windows-header.txt": ("system", "windows.h"),
    "msvc-unistd.txt": ("system", "unistd.h"),
    "download.txt": ("mud", "downloads"),
    "vulkan-header.txt": ("index", "vulkan"),
    "compile-unknown.txt": ("unknown", ""),
    "unsupported.txt": ("system", "Unsupported platform"),
    "nested-ninja.txt": ("mud", "Ninja"),
    "help-semicolon.txt": ("unknown", ""),
    "help-crlf.txt": ("unknown", ""),
    "no-windows-recipe.txt": ("index", "hwloc"),
    "populate.txt": ("mud", "FetchContent_Populate"),
}


class Classify(unittest.TestCase):
    def test_saved_errors(self):
        for name, (cls, detail) in CASES.items():
            with self.subTest(name):
                text = (HERE / "errors" / name).read_text(encoding="utf-8")
                got = run.classify(text, "linux", NAMES)
                self.assertEqual(got["class"], cls, got)
                self.assertIn(detail, got["detail"], got)

    def test_every_saved_error_has_a_case(self):
        self.assertEqual(sorted(p.name for p in (HERE / "errors").glob("*.txt")), sorted(CASES))

    def test_timeout_wins(self):
        text = (HERE / "errors" / "index-find.txt").read_text(encoding="utf-8")
        self.assertEqual(run.classify(text, "linux", NAMES, timed_out=True)["class"], "timeout")

    def test_first_error_is_the_earliest(self):
        text = (HERE / "errors" / "compile-unknown.txt").read_text(encoding="utf-8")
        self.assertIn("use of undeclared identifier", run.first_error(text))
        text = (HERE / "errors" / "pkg-config.txt").read_text(encoding="utf-8")
        first = run.first_error(text)
        self.assertTrue(first.startswith("CMake Error at"), first)
        self.assertIn("libgcrypt>=1.8.0", first)
        self.assertNotIn("error: configuring", first)

    def test_mud_error_and_help(self):
        text = (HERE / "errors" / "in-index-again.txt").read_text(encoding="utf-8")
        error, help_ = run.mud_error(text)
        self.assertTrue(error.startswith("`exiv2` requires"))
        self.assertEqual(help_, "add it with: mud add inih")

    def test_add_help_names_only_index_packages(self):
        self.assertEqual(run.ADD_HELP.findall(
            (HERE / "errors" / "in-index-again.txt").read_text(encoding="utf-8")), ["inih"])
        for name in ("index-find.txt", "index-fetch.txt"):
            text = (HERE / "errors" / name).read_text(encoding="utf-8")
            self.assertEqual(run.ADD_HELP.findall(text), [], name)

    def test_add_help_after_a_missing_lookup(self):
        for name, package in (("help-semicolon.txt", "openssl"), ("help-crlf.txt", "zlib")):
            text = (HERE / "errors" / name).read_text(encoding="utf-8")
            self.assertEqual(run.ADD_HELP.findall(text), [package], name)
            # As a Windows log has it (the repository keeps text files with LF endings).
            self.assertEqual(run.ADD_HELP.findall(text.replace("\n", "\r\n")), [package], name)
        self.assertEqual(run.ADD_HELP.findall(
            "  help: add it with: mud add boost, or leave it to this machine with x\n"), ["boost"])

    def test_add_help_before_more_help_and_crlf(self):
        text = ('  help: mud answered `Boost` "not found": mud add boost; `mud init` writes a '
                'mud.toml\n  help: mud answered `Curses` "not found": mud add ncurses\r\n')
        self.assertEqual(run.ADD_HELP.findall(text), ["boost", "ncurses"])

    def test_missing_lines_name_index_packages(self):
        text = ("    Missing `Allegro` (find_package, optional): if this machine has it, add "
                "`from-machine = [\"Allegro\"]` under [cmake]\r\n"
                "    Missing `SDL2` (find_package, optional): mud add sdl2\r\n"
                "    Missing `LibLZMA` (find_package, optional): mud add xz\n")
        self.assertEqual(run.MISSING_ADD.findall(text), ["sdl2", "xz"])

    def test_index_names_cover_find_names(self):
        names = run.index_names()
        self.assertEqual(names["zlib"], "zlib")
        self.assertEqual(names["png"], "libpng")


class Plan(unittest.TestCase):
    def test_large_alone_and_rest_balanced(self):
        projects = [
            {"name": "big", "size": "large", "systems": ["linux"]},
            {"name": "a", "size": "medium", "systems": ["linux", "macos"]},
            {"name": "b", "size": "small", "systems": ["linux"]},
            {"name": "c", "size": "small", "systems": ["linux"]},
            {"name": "d", "size": "small", "systems": ["linux"]},
        ]
        include = run.plan(projects, ["linux", "macos"], 2)
        linux = [e for e in include if e["system"] == "linux"]
        self.assertEqual(linux[0]["projects"], "big")
        shards = [set(e["projects"].split(",")) for e in linux[1:]]
        self.assertEqual(shards, [{"a"}, {"b", "c", "d"}])
        macos = [e for e in include if e["system"] == "macos"]
        self.assertEqual([e["projects"] for e in macos], ["a"])
        self.assertEqual(macos[0]["os"], "macos-15")

    def test_select_one_system(self):
        projects = [{"name": "a", "systems": ["linux", "macos", "windows"]},
                    {"name": "b", "systems": ["linux"]}]
        got = run.select(projects, "a@windows, b, a@linux")
        self.assertEqual([(p["name"], p["systems"]) for p in got],
                         [("a", ["windows", "linux"]), ("b", ["linux"])])
        self.assertEqual(projects[0]["systems"], ["linux", "macos", "windows"])

    def test_the_list_loads(self):
        projects = run.load_projects()
        self.assertGreaterEqual(len(projects), 70)
        self.assertEqual(sum(p["from"] == "sweep-2" for p in projects), 45)


class Reports(unittest.TestCase):
    def result(self, **kw):
        r = {"name": "p", "system": "linux", "from": "new", "size": "small", "repo": "",
             "ref": "v1", "status": "built", "options": False, "adds": [], "attempts": [],
             "clone_s": 1, "build_s": 2, "total_s": 2, "rebuild_s": 0.5,
             "test": {"result": "pass", "passed": 3, "total": 3}, "run": {"result": "pass"},
             "class": None, "detail": "", "first_error": "", "mud_error": ""}
        r.update(kw)
        return r

    def test_summary_and_merge(self):
        with tempfile.TemporaryDirectory() as tmp:
            first, second = Path(tmp, "1"), Path(tmp, "2")
            first.mkdir()
            second.mkdir()
            (first / "a-linux.json").write_text(json.dumps(self.result(
                name="a", status="failed", class_=None) | {"class": "runner"}))
            (first / "b-linux.json").write_text(json.dumps(self.result(name="b", adds=["zlib"])))
            (second / "a-linux.json").write_text(json.dumps(self.result(name="a")))
            results = run.merge([first, second])
            self.assertEqual(sorted(r["name"] for r in results), ["a", "b"])
            text = run.write_reports(results, Path(tmp, "out"))
            self.assertIn("### linux: 2 / 2 build", text)
            self.assertIn("| builds with no manifest | 1 | a |", text)
            self.assertIn("| builds after adds (1 adds) | 1 | b (+1) |", text)


if __name__ == "__main__":
    unittest.main()
