"""Real builds for another system: fmt and zlib from the index, built with a toolchain file and run
where they can be (docs/notes/cross-building.md). Run by .github/workflows/cross.yml, which installs
what each needs and names it in MUD_TEST_CROSS; elsewhere every test here is skipped."""

import os
import re
import shutil
import struct
import subprocess
import unittest

from mudtest import REPO, MudTestCase

CASES = os.environ.get("MUD_TEST_CROSS", "").split()
if unknown := set(CASES) - {"arm64", "protobuf", "emscripten", "android", "windows-arm64", "shared"}:
    raise SystemExit(f"MUD_TEST_CROSS names no such case: {', '.join(sorted(unknown))}")  # else all is skipped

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


def machine_of(data):
    """What a program or an object file is for, by its first bytes."""
    if data[:4] == b"\x7fELF":
        return {183: "ELF arm64", 62: "ELF x86-64"}.get(struct.unpack_from("<H", data, 18)[0], "ELF other")
    if data[:4] == b"\0asm":
        return "WebAssembly"
    at = 0
    if data[:2] == b"MZ":
        at = struct.unpack_from("<I", data, 0x3C)[0] + 4
    elif data[:4] == b"\0\0\xff\xff":  # an object of /bigobj
        at = 6
    machine = struct.unpack_from("<H", data, at)[0]
    return {0xAA64: "Windows arm64", 0x8664: "Windows x86-64"}.get(machine, f"unknown {data[:8]!r}")


def archive_members(data):
    """The object files in a static library, whichever system's."""
    assert data[:8] == b"!<arch>\n", data[:8]
    at = 8
    while at + 60 <= len(data):
        name = data[at : at + 16].decode("latin-1").rstrip()
        size = int(data[at + 48 : at + 58])
        if name not in ("/", "//", "/SYM64/", "/<ECSYMBOLS>/", "/<HYBRIDMAP>/"):
            yield data[at + 60 : at + 60 + size]
        at += 60 + size + size % 2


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
        """Every object of a static library is for `wanted`."""
        machines = {machine_of(member) for member in archive_members(library.read_bytes())}
        self.assertEqual(machines, {wanted}, msg=str(library))

    def each_builds(self, toolchain, names, rest="", **files):
        """Every library of `names` by itself, so that one that fails does not hide the next."""
        for name in names:
            with self.subTest(name):
                proj = self.make_project("only-" + name, {
                    "mud.toml": f'[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n{name} = "*"\n\n'
                                f'[cmake]\ntoolchain = "{toolchain}"\n' + rest,
                    "src/main.cpp": "int main() {}\n",
                    **{file.replace("_", "."): text for file, text in files.items()}})
                built = self.mud("build", cwd=proj, timeout=900)
                if built.code != 0:  # what its configure tried
                    for log in (*self.home.glob(f"build/{name}-*/config.log"),
                                *self.home.glob(f"build/{name}-*/meson-logs/meson-log.txt")):
                        text = log.read_text(encoding="utf-8", errors="replace")
                        print(f"--- {log}", text[:6000], "...", text[-3000:], sep="\n")
                self.assertOk(built)
                for library in self.libraries(name):
                    self.members_are(library, "ELF arm64")

    def runs_programs_here(self, toolchain, extra="", **files):
        """A project that runs a program of its library, whose own build runs two that it made, and
        a library between them that runs one: with a toolchain file that names no emulator."""
        entries = {}
        for name in ("tc-tool", "tc-tool-user"):
            url, rev = self.lib_repo(name)
            entries[name] = {"version": "1.0.0", "git": url, "rev": rev}
        self.registry(entries)
        proj = self.make_project("programs", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'tc-tool-user = "1"\ntc-tool = "1"\n\n[cmake]\nroot = "CMakeLists.txt"\n'
                        f'toolchain = "{toolchain}"\n' + extra,
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES CXX)\n"
                              "find_package(tc-tool-user REQUIRED)\n"
                              "add_custom_command(OUTPUT own.cpp COMMAND tc-tool::tc-writer own.cpp own)\n"
                              "add_executable(app main.cpp own.cpp)\n"
                              "target_link_libraries(app PRIVATE tc-tool-user::tc-tool-user)\n",
            "main.cpp": '#include <cstdio>\n#include "tc_tool_user.hpp"\nint own();\n'
                        'int main() { std::printf("%d %d %d %d\\n", tc_answer(), tc_second(), tc_user(), own()); }\n',
            **{name.replace("_", "."): text for name, text in files.items()}})
        built = self.mud("build", cwd=proj)
        print(built.err)
        self.assertOk(built)
        self.assertIn("Building tc-second, tc-writer of tc-tool 1.0.0 for this machine", built.err)
        self.assertIn("Building tc-tool 1.0.0 for this machine", built.err)
        return proj, built

    def runs_its_own_program(self, wanted, toolchain, *args):
        """tests/fixtures/generators/motto-fmt: a program of the project, which uses fmt, writes a
        source file of another one. `toolchain` is the text of the file, which names no emulator."""
        proj = self.project("generators/motto-fmt")
        (proj / "cross.cmake").write_text(toolchain, encoding="utf-8")
        built = self.mud("build", "--toolchain", "cross.cmake", *args, cwd=proj)
        print(built.err)
        self.assertOk(built)
        self.assertRegex(built.err, r"Building fmt \S+ for this machine")
        self.assertIn("Building bin_embed of motto v0.1.0 for this machine", built.err)
        ending = ".exe" if os.name == "nt" else ""
        there = ".exe" if wanted.startswith("Windows") else ""
        folder = proj / ".mud/targets/cross/build/dev/bin"
        for name in ("motto", "embed"):
            self.assertEqual(machine_of((folder / f"{name}{there}").read_bytes()), wanted)
        self.assertNotEqual(machine_of((proj / f".mud/host/build/dev/bin/embed{ending}").read_bytes()), wanted)
        self.assertIn("Small tools, joined well.",
                      (folder.parent / "motto.cpp").read_text(encoding="utf-8"))
        self.assertEqual(len(self.entries("fmt")), 2)
        again = self.mud("build", "--toolchain", "cross.cmake", *args, cwd=proj)
        self.assertOk(again)
        self.assertNotRegex(again.err, "Configuring|Building|Resolving")
        return proj

    def libraries(self, name):
        (entry,) = self.entries(name)
        found = [path for ending in ("a", "lib") for path in entry.path.glob(f"lib*/*.{ending}")]
        self.assertTrue(found, msg=str(entry.path))
        return found


RECIPES_MAIN = """#include <cstdio>
#include <cstdlib>
#include <ffi.h>
#include <libusb.h>
#include <pixman.h>
#ifdef WITH_MORE
#include <curses.h>
#include <gmp.h>
#include <libexif/exif-data.h>
#include <sodium.h>
#endif

static int add(int a, int b) { return a + b; }

int main() {
  // libffi: assembly of the processor's own.
  ffi_cif cif;
  ffi_type* types[] = {&ffi_type_sint, &ffi_type_sint};
  int a = 40, b = 2;
  void* values[] = {&a, &b};
  ffi_arg sum = 0;
  if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, 2, &ffi_type_sint, types) != FFI_OK) return 1;
  ffi_call(&cif, FFI_FN(add), &sum, values);
  // pixman: its fast paths too.
  pixman_image_t* image = pixman_image_create_bits(PIXMAN_a8r8g8b8, 64, 64, nullptr, 0);
  pixman_color_t red = {0xffff, 0, 0, 0xffff};
  pixman_rectangle16_t all = {0, 0, 64, 64};
  pixman_image_fill_rectangles(PIXMAN_OP_SRC, image, &red, 1, &all);
  std::printf("%d %08x %d", static_cast<int>(sum), pixman_image_get_data(image)[65], libusb_get_version()->major);
#ifdef WITH_MORE
  mpz_t number;
  mpz_init(number);
  mpz_ui_pow_ui(number, 7, 77);
  char* text = mpz_get_str(nullptr, 10, number);
  ExifData* exif = exif_data_new();
  std::printf(" %.6s %s %d %d", text, curses_version(), exif != nullptr, sodium_init());
#endif
  std::puts("");
}
"""


def recipes_manifest(toolchain, *more, shared=()):
    lines = [f'{name} = {{ version = "*", options = {{ BUILD_SHARED_LIBS = true }} }}' if name in shared
             else f'{name} = "*"' for name in ("libffi", "libusb", "pixman", *more)]
    return ('[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n' + "\n".join(lines)
            + ("\n\n[build]\ndefines = [\"WITH_MORE\"]" if more else "")
            + f'\n\n[cmake]\ntoolchain = "{toolchain}"\n')


@unittest.skipUnless("arm64" in CASES, "needs Linux on x86-64 with the arm64 cross compiler")
class LinuxArm64(Cross):
    MORE = ("gmp", "libexif", "libsodium", "ncurses")

    def test_recipes(self):
        """Libraries of the index whose own configure script or Meson build a recipe runs."""
        self.each_builds("arm64.cmake", ("libffi", "libusb", "pixman", *self.MORE, "libev", "readline"),
                         arm64_cmake=ARM64 + EMULATOR)
        proj = self.make_project("recipes", {
            "mud.toml": recipes_manifest("arm64.cmake", *self.MORE), "arm64.cmake": ARM64 + EMULATOR,
            "src/main.cpp": RECIPES_MAIN})
        run = self.mud("run", cwd=proj, timeout=1500)
        print(run.err, run.out)
        self.assertOk(run)
        self.assertRegex(run.out, r"^42 ffff0000 1 118181 ncurses \S+ 1 0$")  # 7 to the 77th

        # As shared ones, and beside the static ones.
        (proj / "mud.toml").write_text(recipes_manifest("arm64.cmake", *self.MORE, shared=("libusb", "pixman")),
                                       encoding="utf-8")
        run = self.mud("run", cwd=proj, timeout=1500)
        print(run.err, run.out)
        self.assertOk(run)
        for name in ("libusb", "pixman"):
            self.assertEqual(len(self.entries(name)), 2)
            shared = [path for entry in self.entries(name) for path in entry.path.glob("lib/*.so")]
            self.assertEqual([machine_of(path.read_bytes()) for path in shared], ["ELF arm64"])

        # And for this machine.
        text = recipes_manifest("arm64.cmake", *self.MORE)
        (proj / "mud.toml").write_text(text[: text.index("[cmake]")], encoding="utf-8")
        run = self.mud("run", cwd=proj, timeout=1500)
        self.assertOk(run)
        self.assertRegex(run.out, r"^42 ffff0000 1 118181 ")

    def test_a_configure_that_runs_a_program(self):
        url, rev = self.lib_repo("sh-newt")
        self.registry({"newt": {"version": "1.0.5", "git": url, "rev": rev, "build": "autotools",
                                "commands": {"args": ["--with-measure"]}}})
        proj = self.make_project("measures", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nnewt = "1"\n\n'
                        '[cmake]\ntoolchain = "arm64.cmake"\n',
            "arm64.cmake": ARM64,
            "src/main.cpp": '#include <cstdio>\n#include <newt.h>\n'
                            'int main() { std::printf("%d %s\\n", newt_measured(), newt_processor()); }\n'})
        failed = self.mud("build", cwd=proj)
        print(failed.err)
        self.assertExit(failed, 1)
        self.assertIn("set CMAKE_CROSSCOMPILING_EMULATOR in ", failed.err)
        (proj / "arm64.cmake").write_text(ARM64 + EMULATOR, encoding="utf-8")
        run = self.mud("run", cwd=proj)
        print(run.err)
        self.assertOk(run)
        self.assertEqual(run.out, "7 arm64\n")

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
                self.members_are(library, "ELF arm64")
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

    def test_what_runs_here_is_built_for_this_machine(self):
        proj, _ = self.runs_programs_here("arm64.cmake", arm64_cmake=ARM64)
        self.assertEqual(machine_of((proj / ".mud/build/dev/app").read_bytes()), "ELF arm64")
        (proj / "arm64.cmake").write_text(ARM64 + EMULATOR, encoding="utf-8")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.split(), ["42"] * 4)

    def test_a_program_of_the_project_that_its_build_runs(self):
        proj = self.runs_its_own_program("ELF arm64", ARM64)
        with open(proj / "cross.cmake", "a", encoding="utf-8") as file:
            file.write(EMULATOR)
        run = self.mud("run", "--bin", "motto", "--toolchain", "cross.cmake", cwd=proj)
        print(run.err, run.out)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "Small tools, joined well. (0, 0)")

    def test_a_cmake_project_that_runs_its_own_programs(self):
        proj = self.project("generators/motto-cmake")
        (proj / "arm64.cmake").write_text(ARM64, encoding="utf-8")
        built = self.mud("build", "--toolchain", "arm64.cmake", cwd=proj)
        print(built.err)
        self.assertOk(built)
        program = proj / ".mud/targets/arm64/build/dev/motto"
        self.assertEqual(machine_of(program.read_bytes()), "ELF arm64")
        ran = subprocess.run(["qemu-aarch64", "-L", "/usr/aarch64-linux-gnu", program],
                             capture_output=True, text=True, check=True)
        self.assertEqual(ran.stdout.strip(), "0 10 1020")


@unittest.skipUnless("protobuf" in CASES, "needs Linux on x86-64 with the arm64 cross compiler")
class Protobuf(Cross):
    """The example of a project with .proto files: its messages are written by the protoc of this
    machine, of the version whose library is built for the target."""

    def test_messages(self):
        proj = self.tmp / "messages"
        shutil.copytree(REPO / "examples" / "protobuf-messages", proj)
        (proj / "arm64.cmake").write_text(ARM64 + EMULATOR, encoding="utf-8")
        run = self.mud("run", "--toolchain", "arm64.cmake", cwd=proj, timeout=1500)
        print(run.err, run.out)
        self.assertOk(run)
        self.assertRegex(run.err, r"Building protobuf \S+ for this machine")
        self.assertRegex(run.err, r"Finished dev for Linux arm64 in \S+, isolated")
        targets = {}
        for entry in self.entries("protobuf"):
            targets[machine_of(next(entry.path.glob("bin/protoc-*")).read_bytes())] = entry
        self.assertEqual(sorted(targets), ["ELF arm64", "ELF x86-64"])
        again = self.mud("build", "--toolchain", "arm64.cmake", cwd=proj)
        self.assertOk(again)
        self.assertNotRegex(again.err, "Configuring|Resolving")


@unittest.skipUnless("emscripten" in CASES, "needs Emscripten")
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
        for name in ("fmt", "zlib"):
            for library in self.libraries(name):
                self.members_are(library, "WebAssembly")
        self.assertOk(self.mud("test", cwd=proj))

    def test_a_mud_toml_project_and_release(self):
        proj = self.app("app", self.TOOLCHAIN, wrapped=False)
        run = self.mud("run", "--release", cwd=proj)
        print(run.err)
        self.assertOk(run)
        self.assertEqual(run.out.split()[0], "wasm")


@unittest.skipUnless("android" in CASES, "needs the Android NDK")
class Android(Cross):
    """The NDK's own file, told what to build for by options: it brings its compiler and its
    sysroot, as the SDK of a console does. Nothing here runs on this machine."""

    TOOLCHAIN = "$env{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake"
    OPTIONS = '\n[cmake.options]\nANDROID_ABI = "arm64-v8a"\nANDROID_PLATFORM = "android-24"\n'
    LISTS = """cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
find_package(fmt REQUIRED)
find_package(ZLIB REQUIRED)
add_library(engine SHARED src/engine.cpp)
target_link_libraries(engine PRIVATE fmt::fmt ZLIB::ZLIB)
add_executable(app src/main.cpp)
target_link_libraries(app PRIVATE engine fmt::fmt ZLIB::ZLIB)
"""
    ENGINE = """#include <fmt/format.h>
#include <zlib.h>
extern "C" __attribute__((visibility("default"))) int engine_size() {
  return static_cast<int>(fmt::format("{}", zlibVersion()).size());
}
"""

    def test_a_shared_library_and_a_program(self):
        proj = self.app("an app", self.TOOLCHAIN, CMakeLists_txt=self.LISTS)
        (proj / "src" / "engine.cpp").write_text(self.ENGINE, encoding="utf-8")
        with open(proj / "mud.toml", "a", encoding="utf-8") as file:
            file.write(self.OPTIONS)
        built = self.mud("build", cwd=proj)
        print(built.err)
        self.assertOk(built)
        self.assertRegex(built.err, r"Finished dev for Android arm64 in \S+, isolated")
        for name in ("fmt", "zlib"):
            for library in self.libraries(name):
                self.members_are(library, "ELF arm64")
        for file in ("libengine.so", "app"):
            data = (proj / ".mud" / "build" / "dev" / file).read_bytes()
            self.assertEqual(machine_of(data), "ELF arm64")
        # Nothing to do, in the environment it was configured in.
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err)
        run = self.mud("run", cwd=proj)
        self.assertExit(run, 1)
        self.assertIn("is for Android arm64, and this machine cannot start it", run.err)

    @unittest.skipIf(os.name == "nt", "a configure script needs a Unix shell")
    def test_recipes(self):
        proj = self.make_project("recipes", {
            "mud.toml": recipes_manifest(self.TOOLCHAIN) + self.OPTIONS, "src/main.cpp": RECIPES_MAIN})
        self.each_builds(self.TOOLCHAIN, ("libffi", "libusb", "pixman", "libsodium"), self.OPTIONS)
        built = self.mud("build", cwd=proj, timeout=1500)
        print(built.err)
        self.assertOk(built)
        self.assertEqual(machine_of((proj / ".mud/build/dev/bin/app").read_bytes()), "ELF arm64")

    def test_what_runs_here_is_built_for_this_machine(self):
        proj, _ = self.runs_programs_here(self.TOOLCHAIN, self.OPTIONS)
        self.assertEqual(machine_of((proj / ".mud/build/dev/app").read_bytes()), "ELF arm64")

    def test_a_program_of_the_project_that_its_build_runs(self):
        self.runs_its_own_program(
            "ELF arm64", "set(ANDROID_ABI arm64-v8a)\nset(ANDROID_PLATFORM android-24)\n"
            'include("$ENV{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake")\n')

    def test_beside_the_build_for_this_machine(self):
        proj = self.app("app", self.TOOLCHAIN, wrapped=False)
        (proj / "mud.toml").write_text(MANIFEST.replace("[cmake]\n", ""), encoding="utf-8")
        (proj / "android.cmake").write_text(
            "set(ANDROID_ABI arm64-v8a)\nset(ANDROID_PLATFORM android-24)\n"
            'include("$ENV{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake")\n', encoding="utf-8")
        self.assertOk(self.mud("run", cwd=proj))
        built = self.mud("build", "--toolchain", "android.cmake", cwd=proj)
        print(built.err)
        self.assertOk(built)
        program = proj / ".mud" / "targets" / "android" / "build" / "dev" / "bin" / "app"
        self.assertEqual(machine_of(program.read_bytes()), "ELF arm64")
        for args in ((), ("--toolchain", "android.cmake")):
            again = self.mud("build", *args, cwd=proj)
            self.assertOk(again)
            self.assertNotRegex(again.err, "Configuring|Resolving|Building (fmt|zlib)")
        self.assertEqual(len(self.entries("fmt")), 2)


@unittest.skipUnless("windows-arm64" in CASES, "needs Visual Studio with its ARM64 tools on x64")
class WindowsArm64(Cross):
    """Two lines say it; mud finds the compiler and its environment."""

    TOOLCHAIN = "set(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR ARM64)\n"

    def is_arm64(self, proj, folder, *args, program="app"):
        built = self.mud("build", *args, cwd=proj)
        print(built.err)
        self.assertOk(built)
        self.assertRegex(built.err, r"Finished dev for Windows arm64 in")
        program = next((proj / ".mud").glob(f"{folder}/**/{program}.exe"))
        self.assertEqual(machine_of(program.read_bytes()), "Windows arm64")
        again = self.mud("build", *args, cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err)

    def test_a_cmake_project_beside_the_one_for_x64(self):
        proj = self.app("app", "arm64.cmake", arm64_cmake=self.TOOLCHAIN)
        self.is_arm64(proj, "build")
        for name in ("fmt", "zlib"):
            for library in self.libraries(name):
                self.members_are(library, "Windows arm64")
        run = self.mud("run", cwd=proj)
        self.assertExit(run, 1)
        self.assertIn("is for Windows arm64, and this machine cannot start it", run.err)
        (proj / "mud.toml").write_text(MANIFEST + 'root = "CMakeLists.txt"\n', encoding="utf-8")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.split()[0], "other")

    def test_what_runs_here_is_built_for_this_machine(self):
        proj, _ = self.runs_programs_here("arm64.cmake", arm64_cmake=self.TOOLCHAIN)
        self.assertEqual(machine_of((proj / ".mud/build/dev/app.exe").read_bytes()), "Windows arm64")

    def test_a_program_of_the_project_that_its_build_runs(self):
        self.runs_its_own_program("Windows arm64", self.TOOLCHAIN)
        proj = self.project("generators/motto-cmake")
        (proj / "arm64.cmake").write_text(self.TOOLCHAIN, encoding="utf-8")
        self.is_arm64(proj, "targets", "--toolchain", "arm64.cmake", program="motto")

    def test_clang_cl_an_open_build_and_a_mud_toml_project(self):
        clang = self.TOOLCHAIN + "".join(
            f"set(CMAKE_{language}_COMPILER clang-cl)\n"
            f"set(CMAKE_{language}_COMPILER_TARGET arm64-pc-windows-msvc)\n" for language in ("C", "CXX"))
        proj = self.app("clang", "arm64.cmake", arm64_cmake=clang)
        with self.subTest("clang-cl"):
            self.is_arm64(proj, "build")
        with self.subTest("mud.toml"):
            proj = self.app("native", "arm64.cmake", wrapped=False, arm64_cmake=self.TOOLCHAIN)
            self.is_arm64(proj, "build")
        with self.subTest("open, without dependencies"):
            proj = self.make_project("open", {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\nadd_executable(app main.cpp)\n",
                "main.cpp": "#include <cstdio>\nint main() { std::puts(\"hello\"); }\n",
                "arm64.cmake": self.TOOLCHAIN})
            self.is_arm64(proj, "targets", "--toolchain", "arm64.cmake")


@unittest.skipUnless("shared" in CASES, "builds libusb and pixman of the index as shared libraries")
class SharedRecipes(Cross):
    """For this machine: the real libusb, as a project needs it that loads it while it runs."""

    LISTS = """cmake_minimum_required(VERSION 3.20)
project(app LANGUAGES C CXX)
find_package(libusb REQUIRED)
find_package(pixman REQUIRED)
get_target_property(file libusb::libusb-1.0 LOCATION)
if(NOT file MATCHES "[.](so|dylib)([.0-9]*)$")
  message(FATAL_ERROR "\\"${file}\\" is not a ${CMAKE_SHARED_LIBRARY_SUFFIX} shared library")
endif()
get_filename_component(name "${file}" NAME)
add_executable(app src/main.cpp)
target_compile_definitions(app PRIVATE "LIBUSB_FILE=\\"${name}\\"")
target_link_libraries(app PRIVATE pixman::pixman-1 ${CMAKE_DL_LIBS})
enable_testing()
add_test(NAME runs COMMAND app)
"""
    MAIN = """#include <cstdio>
#include <dlfcn.h>
#include <pixman.h>
int main() {
  void* library = dlopen(LIBUSB_FILE, RTLD_NOW);
  if (library == nullptr) { std::puts(dlerror()); return 1; }
  auto start = reinterpret_cast<int (*)(void*)>(dlsym(library, "libusb_init"));
  auto stop = reinterpret_cast<void (*)(void*)>(dlsym(library, "libusb_exit"));
  if (start(nullptr) == 0) stop(nullptr);
  std::puts(pixman_version_string());
}
"""

    @unittest.skipUnless(os.name == "nt", "for Windows")
    def test_libusb_on_windows(self):
        """Its `sources` recipe, and the `.def` file that lists what the library exports."""
        manifest = """[package]
name = "app"
version = "0.1.0"

[dependencies.libusb]
version = "*"
options = { BUILD_SHARED_LIBS = true }

[dependencies.libusb.windows.sources]
files = ["libusb/*.c", "libusb/os/*_windows.c", "libusb/os/windows_common.c", "libusb/os/windows_usbdk.c",
         "libusb/os/windows_winusb.c", "libusb/libusb-1.0.def"]
include = ["libusb", "msvc"]
headers = ["libusb/libusb.h"]
"""
        main = """#include <cstdio>
#include <libusb.h>
int main() {
  if (libusb_init(nullptr) == 0) libusb_exit(nullptr);
  std::printf("%d\\n", libusb_get_version()->major);
}
"""
        everything = "BUILD_SHARED_LIBS = true, CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true"
        plain = manifest[: manifest.index("[dependencies.libusb.windows")].replace("BUILD_SHARED_LIBS = true", everything)
        for name, text in (("def", manifest), ("everything", plain)):
            with self.subTest(name):
                proj = self.make_project(name, {"mud.toml": text, "src/main.cpp": main})
                run = self.mud("run", cwd=proj, timeout=900)
                print(run.err, run.out)
                self.assertOk(run)
                self.assertEqual(run.out, "1\n")
                self.assertTrue(list((proj / ".mud/build/dev/bin").glob("*usb*.dll")))

    @unittest.skipIf(os.name == "nt", "for Linux and macOS")
    def test_libusb_and_pixman(self):
        proj = self.make_project("app", {"CMakeLists.txt": self.LISTS, "src/main.cpp": self.MAIN})

        def ask(name):
            text = (proj / "mud.toml").read_text(encoding="utf-8")
            changed = re.sub(rf'(?m)^{name} = ("[^"]*")',
                             rf"{name} = {{ version = \1, options = {{ BUILD_SHARED_LIBS = true }} }}", text)
            self.assertNotEqual(changed, text)
            (proj / "mud.toml").write_text(changed, encoding="utf-8")

        self.assertOk(self.mud("add", "libusb", "pixman", cwd=proj))
        ask("pixman")
        failed = self.mud("build", cwd=proj, timeout=900)
        print(failed.err)
        self.assertExit(failed, 1)
        self.assertIn("this project needs `libusb` as a shared library: set `options = { BUILD_SHARED_LIBS = "
                      "true }` on it in mud.toml", failed.err)
        ask("libusb")
        run = self.mud("run", cwd=proj, timeout=900)
        print(run.err, run.out)
        self.assertOk(run)
        self.assertRegex(run.out, r"^0\.\d+\.\d+$")
        self.assertOk(self.mud("test", cwd=proj))
        by_hand = subprocess.run([str(proj / ".mud/build/dev/app")], cwd=self.tmp, capture_output=True, text=True)
        self.assertEqual(by_hand.stdout, run.out, msg=repr(by_hand))


if __name__ == "__main__":
    unittest.main()
