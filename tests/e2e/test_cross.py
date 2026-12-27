"""Real builds for another system: fmt and zlib from the index, built with a toolchain file and run
where they can be (docs/notes/cross-building.md). Run by .github/workflows/cross.yml, which installs
what each needs and names it in MUD_TEST_CROSS; elsewhere every test here is skipped."""

import os
import shutil
import subprocess
import unittest
from pathlib import Path

from mudtest import MudTestCase

CASE = os.environ.get("MUD_TEST_CROSS", "")

MAIN = """#include <cstdio>
#include <cstring>
#include <fmt/format.h>
#include <zlib.h>

int main() {
#if defined(__EMSCRIPTEN__)
  const char* processor = "wasm";
#elif defined(__aarch64__)
  const char* processor = "arm64";
#else
  const char* processor = "other";
#endif
  const char text[] = "a text that is packed and unpacked, packed and unpacked, packed and unpacked";
  unsigned char packed[256];
  unsigned char unpacked[256];
  uLongf packed_size = sizeof packed;
  uLongf size = sizeof unpacked;
  if (compress(packed, &packed_size, reinterpret_cast<const Bytef*>(text), sizeof text) != Z_OK ||
      uncompress(unpacked, &size, packed, packed_size) != Z_OK || std::memcmp(unpacked, text, size) != 0) {
    return 1;
  }
  std::puts(fmt::format("{} {} {}", processor, size, packed_size < size).c_str());
}
"""
CMAKELISTS = """cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
find_package(fmt REQUIRED)
find_package(ZLIB REQUIRED)
add_executable(app src/main.cpp)
target_link_libraries(app PRIVATE fmt::fmt ZLIB::ZLIB)
enable_testing()
add_test(NAME runs COMMAND app)
"""
MANIFEST = """[package]
name = "app"
version = "0.1.0"

[dependencies]
fmt = "12.2.1"
zlib = "1.3.1"

[cmake]
"""

ARM64 = """set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)
set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
"""
EMULATOR = 'set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-aarch64;-L;/usr/aarch64-linux-gnu")\n'


class Cross(MudTestCase):
    def app(self, name, toolchain, wrapped=True, **files):
        contents = {
            "mud.toml": MANIFEST + ('root = "CMakeLists.txt"\n' if wrapped else "")
            + f'toolchain = "{toolchain}"\n',
            "src/main.cpp": MAIN,
        }
        if wrapped:
            contents["CMakeLists.txt"] = CMAKELISTS
        contents.update({name.replace("_", "."): text for name, text in files.items()})
        return self.make_project(name, contents)

    def members_are(self, library, wanted):
        """Every object of a static library is for the target, as `file` says."""
        folder = self.tmp / "members" / library.name
        folder.mkdir(parents=True)
        subprocess.run([os.environ.get("MUD_TEST_AR", "ar"), "x", str(library)], cwd=folder, check=True)
        said = subprocess.run(["file", *map(str, folder.iterdir())], capture_output=True, text=True).stdout
        self.assertTrue(said.splitlines())
        for line in said.splitlines():
            self.assertIn(wanted, line)

    def libraries(self, name):
        (entry,) = self.entries(name)
        found = list(entry.path.glob("lib*/*.a"))
        self.assertTrue(found, msg=str(entry.path))
        return found


@unittest.skipUnless(CASE == "arm64", "needs Linux on x86-64 with the arm64 cross compiler")
class LinuxArm64(Cross):
    def test_a_cmake_project(self):
        proj = self.app("app", "arm64.cmake", arm64_cmake=ARM64 + EMULATOR)
        run = self.mud("run", cwd=proj)
        print(run.err)
        self.assertOk(run)
        self.assertEqual(run.out.split(), ["arm64", "77", "true"], msg=repr(run))
        self.assertIn("Using the toolchain file `arm64.cmake`, for Linux arm64", run.err)
        self.assertRegex(run.err, r"Finished dev for Linux arm64 in \S+, isolated")
        for name in ("fmt", "zlib"):
            for library in self.libraries(name):
                self.members_are(library, "ARM aarch64")
        self.assertOk(self.mud("test", cwd=proj))

        # The same machine's own build stands beside it.
        native = self.app("native", "arm64.cmake")
        (native / "mud.toml").write_text(MANIFEST + 'root = "CMakeLists.txt"\n', encoding="utf-8")
        run = self.mud("run", cwd=native)
        self.assertOk(run)
        self.assertEqual(run.out.split()[0], "other")
        self.assertEqual(len(self.entries("fmt")), 2)

    def test_a_mud_toml_project_and_release(self):
        proj = self.app("app", "arm64.cmake", wrapped=False, arm64_cmake=ARM64 + EMULATOR)
        run = self.mud("run", "--release", cwd=proj)
        print(run.err)
        self.assertOk(run)
        self.assertEqual(run.out.split()[0], "arm64")

    def test_without_an_emulator(self):
        proj = self.app("app", "arm64.cmake", arm64_cmake=ARM64)
        run = self.mud("run", cwd=proj)
        print(run.err)
        self.assertExit(run, 1)
        self.assertIn("`.mud/build/dev/app` is for Linux arm64, and this machine cannot start it", run.err)

    def test_a_library_that_runs_a_program_it_built(self):
        url, rev = self.lib_repo("tc-tool")
        self.registry({"tc-tool": {"version": "1.0.0", "git": url, "rev": rev}})
        files = {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\ntc-tool = "1"\n\n'
                        '[cmake]\ntoolchain = "arm64.cmake"\n',
            "src/main.cpp": '#include <cstdio>\n#include "tc_tool.hpp"\n'
                            'int main() { std::printf("%d\\n", tc_answer()); }\n',
            "arm64.cmake": ARM64,
        }
        proj = self.make_project("tool", files)
        failed = self.mud("build", cwd=proj)
        print(failed.err)
        self.assertExit(failed, 1)
        self.assertIn("its build runs a program that it has just built, for Linux arm64", failed.err)
        (proj / "arm64.cmake").write_text(ARM64 + EMULATOR, encoding="utf-8")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "42")


@unittest.skipUnless(CASE == "emscripten", "needs Emscripten")
class Emscripten(Cross):
    """The SDK's own toolchain file, outside the project, named through the environment."""

    TOOLCHAIN = "$env{EMSDK}/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake"

    def test_a_cmake_project(self):
        proj = self.app("app", self.TOOLCHAIN)
        run = self.mud("run", cwd=proj)
        print(run.err)
        self.assertOk(run)
        self.assertEqual(run.out.split(), ["wasm", "77", "true"], msg=repr(run))
        self.assertRegex(run.err, r"Finished dev for Emscripten wasm32 in \S+, isolated")
        os.environ["MUD_TEST_AR"] = str(
            Path(os.environ["EMSDK"]) / "upstream" / "bin" / "llvm-ar")
        for name in ("fmt", "zlib"):
            for library in self.libraries(name):
                self.members_are(library, "WebAssembly")
        self.assertOk(self.mud("test", cwd=proj))

    def test_a_mud_toml_project_and_release(self):
        proj = self.app("app", self.TOOLCHAIN, wrapped=False)
        built = self.mud("build", "--release", cwd=proj)
        print(built.err)
        self.assertOk(built)
        program = next((proj / ".mud" / "build" / "release" / "bin").glob("app*"))
        ran = subprocess.run([shutil.which("node"), str(program)], capture_output=True, text=True)
        self.assertEqual(ran.stdout.split()[:1], ["wasm"], msg=ran.stderr)


if __name__ == "__main__":
    unittest.main()
