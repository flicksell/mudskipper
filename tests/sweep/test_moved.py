#!/usr/bin/env python3
"""Unit tests of moved.py: python3 tests/sweep/test_moved.py"""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import moved  # noqa: E402


class Linked(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.build = Path(folder.name) / "build"
        self.store = Path(folder.name) / "store"
        self.entry = self.store / "enet-0123456789abcdef"
        (self.entry / "lib").mkdir(parents=True)
        self.build.mkdir()
        (self.entry / ".mud-meta.json").write_text("{}", encoding="utf-8")
        (self.entry / "lib" / "libenet.a").write_text("", encoding="utf-8")

    def verdict(self, libraries, includes=""):
        (self.build / "build.ninja").write_text(
            f"build a.o: CXX a.cpp\n  INCLUDES = {includes}\n"
            f"build app: LINK a.o\n  LINK_LIBRARIES = {libraries}\n", encoding="utf-8")
        return moved.verdict({"links": moved.linked(self.build, self.store, "enet")})

    def test_where_the_library_comes_from(self):
        ours = f"{self.entry}/lib/libenet.a"
        self.assertEqual(self.verdict(ours), "yes")
        self.assertEqual(self.verdict("/usr/lib/libenet.so /usr/lib/libz.so"), "no, the machine's")
        self.assertEqual(self.verdict("-lenet"), "no, the machine's")
        self.assertEqual(self.verdict(f"-L{self.entry}/lib -lenet"), "yes")
        self.assertEqual(self.verdict(f"{ours} /usr/lib/libenet.so.7"), "both")
        self.assertEqual(self.verdict("/usr/lib/libz.so"), "neither")
        self.assertEqual(self.verdict("vendored/libenet.a"), "neither")
        self.assertEqual(self.verdict("", f"-isystem {self.entry}/include"), "yes, its headers")

    def test_what_status_offers(self):
        text = ("Package  From                                 To move it to mud\n"
                "ZLIB     this machine: /usr, not isolated     mud add zlib\n"
                "gone     not found: find_package, optional    mud add gone\n"
                "ENet     pkg-config: /usr, not isolated       mud add enet\n"
                "Qt6      this machine: /usr, not isolated     not in the index: mud add <name> --git <url>\n")
        self.assertEqual(sorted(moved.OFFERED.findall(text)), ["enet", "zlib"])


if __name__ == "__main__":
    unittest.main()
