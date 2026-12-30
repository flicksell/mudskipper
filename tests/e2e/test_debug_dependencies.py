"""How the libraries of each profile are built (docs/contracts/toolchain.md, "User-facing profiles"):
optimised and without debug information, unless the project asks for `[build] debug-dependencies`,
and with the classes of their headers as the project's own code has them. Read from the library
itself, on every system and with every compiler."""

import os
import re
import unittest

from mudtest import MudTestCase

# Asks for a CMake older than every policy these settings need, and links a program.
CMAKE = """\
cmake_minimum_required(VERSION 3.5)
project(plain CXX)
if(MSVC) # as libgit2 and assimp do
  set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} /Od /RTC1")
endif()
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
  return "built"
#ifdef NDEBUG
      " ndebug"
#endif
#ifdef __OPTIMIZE__
      " optimised"
#endif
#ifdef __MSVC_RUNTIME_CHECKS // cl's /RTC1, which goes with no optimisation only
      " runtime-checks"
#endif
#ifdef _DEBUG
      " debug-runtime"
#endif
#ifdef _DLL
      " dll-runtime"
#endif
      ;
}
int last(const Checked& checked) { return checked.last; }
std::vector<int> numbers() { return {1, 2, 3}; }
"""
# A class that has other members with NDEBUG than without it.
HEADER = """\
#pragma once
#include <vector>
struct Checked {
  int first = 1;
#ifndef NDEBUG
  int checks[4] = {};
#endif
  int last = 7;
};
const char* plain();
int last(const Checked& checked);
std::vector<int> numbers();
"""
MAIN = """\
#include <cstdio>
#include <plain.hpp>
int main() {
  int sum = 0;
  for (int number : numbers()) sum += number;
  std::printf("%s %s\\n", plain(), last(Checked{}) == 7 && sum == 6 ? "same-classes" : "other-classes");
}
"""
# The sections of debug information in an object of each system. MSVC's `.debug$S` is in all.
MARKS = (b".debug_info", b"__debug_info", b".debug$T")


class DebugDependencies(MudTestCase):
    def setUp(self):
        super().setUp()
        self.publish("plain", CMAKE)

    def publish(self, repository, cmake):
        """Makes `cmake` and the sources the library `plain` of the index."""
        folder = self.tmp / "libs" / repository
        folder.mkdir(parents=True)
        for name, text in {"CMakeLists.txt": cmake, "plain.cpp": SOURCE, "plain.hpp": HEADER,
                           "tool.cpp": '#include "plain.hpp"\nint main() { return plain() == nullptr; }\n'}.items():
            (folder / name).write_text(text, encoding="utf-8")
        self._git(folder, "init", "--quiet")
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", "plain")
        self.registry({"plain": {"version": "1.0.0", "git": folder.as_uri(), "rev": self._git(folder, "rev-parse", "HEAD")}})

    def built(self, project, *args, build="", library=""):
        """What the library says it was built with, and its one new store entry: whether its
        library holds debug information, and the PDB files its build made."""
        (project / "mud.toml").write_text(
            f'[package]\nname = "app"\nversion = "0.1.0"\n\n[build]\n{build}\n[dependencies]\n{library or 'plain = "1.0"'}\n', encoding="utf-8")
        before = {entry.path for entry in self.entries("plain")}
        run = self.mud("run", *args, cwd=project)
        self.assertOk(run)
        new = [entry for entry in self.entries("plain") if entry.path not in before]
        self.assertEqual(len(new), 1, msg=repr(run))
        library = next(path for path in (new[0].path / "lib").iterdir() if path.suffix in (".a", ".lib"))
        self.msvc = library.suffix == ".lib"
        data = library.read_bytes()
        pdb = new[0].path / "share" / "pdb.txt"
        pdb = pdb.read_text(encoding="utf-8") if pdb.exists() else ""
        return run.out.split(), any(mark in data for mark in MARKS), pdb

    def test_none_unless_asked_for(self):
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        words, debug, pdb = self.built(project)
        self.assertFalse(debug)
        self.assertEqual(pdb, "")
        # All else is as the profile has it.
        runtime = ["debug-runtime", "dll-runtime"] if self.msvc else []
        # Optimised, with its assertions and with the project's classes. MSVC has no macro for the first.
        self.assertEqual(words, ["built", *([] if self.msvc else ["optimised"]), *runtime, "same-classes"])
        # Asked for: another entry, built as the project's own code is, with the debug information
        # in the library where a .pdb file would be lost.
        again, debug, _ = self.built(project, build="debug-dependencies = true\n")
        self.assertTrue(debug)
        self.assertEqual(again, ["built", *(["runtime-checks"] if self.msvc else []), *runtime, "same-classes"])
        # A release build has none either way, and one entry for both.
        words, debug, pdb = self.built(project, "--release", build="debug-dependencies = true\n")
        self.assertFalse(debug)
        self.assertEqual(pdb, "")
        self.assertIn("ndebug", words)
        self.assertEqual(words[-1], "same-classes")
        count = len(self.entries("plain"))
        manifest = (project / "mud.toml").read_text(encoding="utf-8")
        (project / "mud.toml").write_text(re.sub("debug-dependencies.*\n", "", manifest), encoding="utf-8")
        self.assertOk(self.mud("build", "--release", cwd=project))
        self.assertEqual(len(self.entries("plain")), count)

    def test_a_library_that_asks_for_a_new_cmake(self):
        # As SDL: under the policies of CMake 4, /RTC1 is not among the build type's flags.
        self.publish("newer", CMAKE.replace("VERSION 3.5", "VERSION 3.5...4.0"))
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        words, debug, _ = self.built(project)
        self.assertFalse(debug)
        self.assertEqual(words, ["built", *(["debug-runtime", "dll-runtime"] if self.msvc else ["optimised"]), "same-classes"])
        words, debug, _ = self.built(project, build="debug-dependencies = true\n")
        self.assertTrue(debug)
        self.assertEqual("runtime-checks" in words, self.msvc)

    def test_a_library_built_by_a_recipe_is_built_the_same_way(self):
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        recipe = '[dependencies.plain]\nversion = "1.0"\nbuild = "sources"\nsources = { files = ["plain.cpp"], headers = ["plain.hpp"] }\n'
        words, debug, _ = self.built(project, library=recipe)
        self.assertFalse(debug)
        self.assertEqual(words, ["built", *(["debug-runtime", "dll-runtime"] if self.msvc else ["optimised"]), "same-classes"])
        words, _, _ = self.built(project, "--release", library=recipe)
        self.assertIn("ndebug", words)
        self.assertEqual(words[-1], "same-classes")

    @unittest.skipUnless(os.name == "nt", "the MSVC runtime library")
    def test_a_library_that_asks_for_an_old_cmake_gets_the_static_runtime(self):
        project = self.make_project("app", {"mud.toml": "", "src/main.cpp": MAIN})
        words, debug, _ = self.built(project, build='msvc-runtime = "static"\n')
        if not self.msvc:
            self.skipTest("the compiler has no MSVC runtime library")
        self.assertEqual(words, ["built", "debug-runtime", "same-classes"])
        self.assertFalse(debug)


if __name__ == "__main__":
    unittest.main()
