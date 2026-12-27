"""Libraries are built without debug information unless the project asks for it with `[build]
debug-dependencies` (docs/contracts/toolchain.md, "User-facing profiles"). Read from the library
itself, on every system and with every compiler."""

import os
import re
import unittest

from mudtest import MudTestCase

# Asks for a CMake older than every policy these settings need, and links a program.
CMAKE = """\
cmake_minimum_required(VERSION 3.5)
project(plain CXX)
add_library(plain STATIC plain.cpp)
target_include_directories(plain PUBLIC $<INSTALL_INTERFACE:include>)
add_executable(tool tool.cpp)
target_link_libraries(tool plain)
install(TARGETS plain EXPORT plain-config DESTINATION lib)
install(EXPORT plain-config NAMESPACE plain:: DESTINATION lib/cmake/plain)
install(FILES plain.hpp DESTINATION include)
install(CODE "
  file(GLOB_RECURSE found \\"${CMAKE_BINARY_DIR}/*.pdb\\")
  file(WRITE \\"${CMAKE_BINARY_DIR}/pdb.txt\\" \\"\\${found}\\")")
install(FILES ${CMAKE_BINARY_DIR}/pdb.txt DESTINATION share)
if(MSVC) # as glew does
  install(FILES $<TARGET_PDB_FILE:tool> DESTINATION bin CONFIGURATIONS Debug)
endif()
"""
SOURCE = """\
#include "plain.hpp"
struct Named { int number; };
const char* plain() {
  Named named{1};
  (void)named;
  return ""
#ifdef NDEBUG
      " ndebug"
#endif
#ifdef __OPTIMIZE__
      " optimised"
#endif
#ifdef _DEBUG
      " debug-runtime"
#endif
#ifdef _DLL
      " dll-runtime"
#endif
      ;
}
"""
MAIN = """\
#include <cstdio>
#include <plain.hpp>
int main() { std::printf("%s\\n", plain()); }
"""
# The sections of debug information in an object of each system. MSVC's `.debug$S` is in all.
MARKS = (b".debug_info", b"__debug_info", b".debug$T")


class DebugDependencies(MudTestCase):
    def setUp(self):
        super().setUp()
        folder = self.tmp / "libs" / "plain"
        folder.mkdir(parents=True)
        for name, text in {"CMakeLists.txt": CMAKE, "plain.cpp": SOURCE, "plain.hpp": "const char* plain();\n",
                           "tool.cpp": '#include "plain.hpp"\nint main() { return plain() == nullptr; }\n'}.items():
            (folder / name).write_text(text, encoding="utf-8")
        self._git(folder, "init", "--quiet")
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", "plain")
        self.registry({"plain": {"version": "1.0.0", "git": folder.as_uri(), "rev": self._git(folder, "rev-parse", "HEAD")}})

    def built(self, project, *args, build=""):
        """What the library says it was built with, and its one new store entry: whether its
        library holds debug information, and the PDB files its build made."""
        (project / "mud.toml").write_text(
            f'[package]\nname = "app"\nversion = "0.1.0"\n\n[build]\n{build}\n[dependencies]\nplain = "1.0"\n', encoding="utf-8")
        before = {entry.path for entry in self.entries("plain")}
        run = self.mud("run", *args, cwd=project)
        self.assertOk(run)
        new = [entry for entry in self.entries("plain") if entry.path not in before]
        self.assertEqual(len(new), 1, msg=repr(run))
        library = next(path for path in (new[0].path / "lib").iterdir() if path.suffix in (".a", ".lib"))
        self.msvc = library.suffix == ".lib"
        data = library.read_bytes()
        pdb = (new[0].path / "share" / "pdb.txt").read_text(encoding="utf-8")
        return run.out.split(), any(mark in data for mark in MARKS), pdb

    def test_none_unless_asked_for(self):
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        words, debug, pdb = self.built(project)
        self.assertFalse(debug)
        self.assertEqual(pdb, "")
        # All else is as the profile has it.
        self.assertEqual(words, ["debug-runtime", "dll-runtime"] if self.msvc else ["ndebug", "optimised"])
        # Asked for: another entry, with it, and where a .pdb file would be lost, in the library.
        again, debug, _ = self.built(project, build="debug-dependencies = true\n")
        self.assertTrue(debug)
        self.assertEqual(again, words)
        # A release build has none either way, and one entry for both.
        words, debug, pdb = self.built(project, "--release", build="debug-dependencies = true\n")
        self.assertFalse(debug)
        self.assertEqual(pdb, "")
        self.assertIn("ndebug", words)
        count = len(self.entries("plain"))
        manifest = (project / "mud.toml").read_text(encoding="utf-8")
        (project / "mud.toml").write_text(re.sub("debug-dependencies.*\n", "", manifest), encoding="utf-8")
        self.assertOk(self.mud("build", "--release", cwd=project))
        self.assertEqual(len(self.entries("plain")), count)

    @unittest.skipUnless(os.name == "nt", "the MSVC runtime library")
    def test_a_library_that_asks_for_an_old_cmake_gets_the_static_runtime(self):
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        words, debug, _ = self.built(project, build='msvc-runtime = "static"\n')
        if not self.msvc:
            self.skipTest("the compiler has no MSVC runtime library")
        self.assertEqual(words, ["debug-runtime"])
        self.assertFalse(debug)


if __name__ == "__main__":
    unittest.main()
