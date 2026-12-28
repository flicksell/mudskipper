#!/usr/bin/env python3
"""Unit tests of the timing script's readers: python3 tests/sweep/test_speed.py"""

import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import speed  # noqa: E402


def event(kind, name, at, place=""):
    return {"ph": kind, "name": name, "ts": at, "args": {"location": place}}


class Speed(unittest.TestCase):
    def test_the_hooks_own_time_is_apart_from_the_searches_it_starts(self):
        hook = "/h/hook/mud-hook.cmake:10"
        events = [
            event("B", "find_package", 0, "/p/CMakeLists.txt:3"),
            event("B", "set", 1_000_000, hook), event("E", "set", 2_000_000),
            event("B", "find_package", 2_000_000, hook),
            event("B", "find_library", 3_000_000, "/c/FindX.cmake:1"), event("E", "find_library", 5_000_000),
            event("E", "find_package", 6_000_000),
            event("E", "find_package", 10_000_000),
        ]
        text = speed.profile(events)
        self.assertTrue(text.startswith("all 10.00s; the hook's own commands 1.00s in 2 calls; "
                                        "searches it started 2.00s\n"), text)
        self.assertIn("find_library (FindX.cmake)", text)

    def test_a_trace_that_was_cut_off_is_read(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "t.json"
            path.write_text('[{"ph": "B", "name": "a", "ts": 1}, {"ph": "E", "ts": 2}, {"ph', encoding="utf-8")
            self.assertEqual(len(speed.read_trace(path)), 2)

    def test_every_configure_of_a_build_is_counted(self):
        lines = [(1.0, "/t/cmake -S /p -B /p/.mud/build/dev -G Ninja"), (3.0, f"{speed.CONFIGURED} /p/b"),
                 (4.0, "C:/t/cmake.exe -S /p -B b"), (4.5, f"{speed.CONFIGURED} b"), (5.0, "/t/ninja -v")]
        self.assertEqual(speed.configures({"lines": lines}), [2.0, 0.5])
        self.assertTrue(speed.NINJA_STARTS.search("/t/ninja.exe -j 4 -v"))
        self.assertFalse(speed.NINJA_STARTS.search("/t/cmake -S . -DCMAKE_MAKE_PROGRAM=/t/ninja -DX=1"))

    def test_the_table_has_medians_and_what_is_more_than_cmake(self):
        result = {"name": "p", "system": "linux", "sources": 3, "full_builds": 3, "source": "a.c",
                  "lists": "CMakeLists.txt", "builds": {
                      "cmake": {"times": {"nothing": [1.0, 9.0, 2.0]}, "failed": ""},
                      "mud": {"times": {"nothing": [2.5, 2.4, 2.6], "status": [0.1]}, "failed": "",
                              "lookups": 7}}}
        text = speed.table([result])
        self.assertIn("| nothing | 2.00 | 2.50 (+0.50) |", text)
        self.assertIn("| status | - | 0.10 |", text)


if __name__ == "__main__":
    unittest.main()
