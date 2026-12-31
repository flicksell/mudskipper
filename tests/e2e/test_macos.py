"""End-to-end tests of what only macOS has: the macOS release and the processors a project is
built for, which its dependencies follow, and the SDK, which an update replaces
(docs/contracts/toolchain.md, "macOS target" and "An updated compiler or SDK")."""

import glob
import os
import subprocess
import sys
import unittest
from pathlib import Path

from mudtest import MudTestCase
from test_deps_backends import commands
from test_shared_libraries import OTTER_MAIN, SHARED

MAIN_C = '#include <stdio.h>\n#include "alpha/alpha.h"\nint main(void) { printf("%d\\n", alpha_value()); return 0; }\n'

# CMake before 4.5 drops these two variables on the first configure unless they are cache entries.
CMAKE = """cmake_minimum_required(VERSION 3.20)
{before}project(app LANGUAGES C)
find_package(alpha CONFIG REQUIRED)
add_executable(app main.c)
target_link_libraries(app PRIVATE alpha::alpha)
"""


@unittest.skipUnless(sys.platform == "darwin", "only macOS has a deployment target")
class MacosTarget(MudTestCase):
    def setUp(self):
        super().setUp()
        url, rev = self.lib_repo("alpha", tag="v1")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})

    def tool(self, *args):
        return subprocess.run(args, capture_output=True, text=True, check=True).stdout

    def built_for(self, file):
        """The oldest macOS that the objects of `file` name, as a set of versions."""
        lines = [line.split() for line in self.tool("otool", "-l", str(file)).splitlines()]
        return {line[1] for line in lines if line[:1] == ["minos"]}

    def libraries(self):
        """What each build of alpha in the store was built for."""
        return [self.built_for(entry.path / "lib/libalpha.a") for entry in self.entries("alpha")]

    def app(self, before="", manifest=None):
        files = {"CMakeLists.txt": CMAKE.format(before=before), "main.c": MAIN_C}
        if manifest is not None:
            files["mud.toml"] = manifest
        proj = self.make_project("app", files)
        if manifest is None:
            self.assertOk(self.mud("add", "alpha", cwd=proj))
        return proj

    def test_libraries_are_built_for_the_deployment_target_of_the_project(self):
        proj = self.app('set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")\n')
        program = proj / ".mud/build/dev/app"
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertIn("Using macOS 13.0 for the dependencies of `app`, as for itself", built.err)
        self.assertEqual(self.built_for(program), {"13.0"})
        self.assertIn({"13.0"}, self.libraries())
        self.assertNotIn("newer", built.err)  # the linker's warning about a library

        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Using macOS", again.err)
        self.assertNotIn("Building", again.err)

        # Ninja configures an edited project by itself, and a library for a newer macOS links.
        (proj / "CMakeLists.txt").write_text(
            CMAKE.format(before='set(CMAKE_OSX_DEPLOYMENT_TARGET 12.0 CACHE STRING "" FORCE)\n'), encoding="utf-8")
        edited = self.mud("build", cwd=proj)
        self.assertOk(edited)
        self.assertIn("Using macOS 12.0 for the dependencies of `app`", edited.err)
        self.assertEqual(self.built_for(program), {"12.0"})
        self.assertIn({"12.0"}, self.libraries())

    def test_a_target_that_a_library_does_not_build_for_can_be_changed(self):
        line = 'set(CMAKE_OSX_DEPLOYMENT_TARGET "{}" CACHE STRING "" FORCE)\n'
        proj = self.app(line.format("13.0"))
        self.assertOk(self.mud("build", cwd=proj))
        lists = proj / "CMakeLists.txt"
        lists.write_text(CMAKE.format(before=line.format("13,0")), encoding="utf-8")
        self.assertFailed(self.mud("build", cwd=proj))
        self.assertFailed(self.mud("build", cwd=proj))  # a second time too, with nothing changed
        lists.write_text(CMAKE.format(before=line.format("12.0")), encoding="utf-8")
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertEqual(self.built_for(proj / ".mud/build/dev/app"), {"12.0"})
        self.assertIn({"12.0"}, self.libraries())

    def test_the_deployment_target_of_the_environment_reaches_the_libraries(self):
        proj = self.app()
        env = self.env()
        env["MACOSX_DEPLOYMENT_TARGET"] = "13.0"
        built = self.mud("build", cwd=proj, env=env)
        self.assertOk(built)
        self.assertEqual(self.built_for(proj / ".mud/build/dev/app"), {"13.0"})
        self.assertIn({"13.0"}, self.libraries())

        # Without it, the project and its library are for this machine again.
        back = self.mud("build", cwd=proj)
        self.assertOk(back)
        self.assertIn("Using this machine's macOS and processor for the dependencies", back.err)
        self.assertNotEqual(self.built_for(proj / ".mud/build/dev/app"), {"13.0"})

    def test_an_isolated_build_keeps_the_deployment_target_of_the_project(self):
        options = '[cmake]\n{root}options = {{ CMAKE_OSX_DEPLOYMENT_TARGET = "13.0" }}\n'
        head = '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nalpha = "1.0.0"\n\n'
        wrapped = self.app(manifest=head + options.format(root='root = "CMakeLists.txt"\n'))
        native = self.make_project(
            "native", {"mud.toml": head + options.format(root=""), "src/main.c": MAIN_C})
        written = self.make_project("written", {
            "mud.toml": head + '[cmake]\nroot = "CMakeLists.txt"\n', "main.c": MAIN_C,
            "CMakeLists.txt": CMAKE.format(before='set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")\n')})
        for proj, program in ((wrapped, "app"), (native, "bin/app"), (written, "app")):
            with self.subTest(proj.name):
                built = self.mud("build", cwd=proj)
                self.assertOk(built)
                self.assertIn(", isolated", built.err)
                self.assertEqual(self.built_for(proj / ".mud/build/dev" / program), {"13.0"})
                self.assertIn({"13.0"}, self.libraries())

    def with_toolchain_file(self, text, before):
        proj = self.app(before, manifest=(
            '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nalpha = "1.0.0"\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\ntoolchain = "mac.cmake"\n'))
        (proj / "mac.cmake").write_text("set(CMAKE_SYSTEM_NAME Darwin)\n" + text, encoding="utf-8")
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        return built, self.built_for(proj / ".mud/build/dev/app")

    def test_a_toolchain_file_that_names_a_deployment_target_decides(self):
        built, program = self.with_toolchain_file("set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0)\n", "")
        self.assertEqual(program, {"13.0"})
        # Built with the file, once, and not again for what the project compiles with.
        self.assertEqual(self.libraries(), [{"13.0"}])
        self.assertNotIn("for the dependencies of", built.err)

    def test_a_toolchain_file_for_this_system_leaves_the_target_to_the_project(self):
        built, program = self.with_toolchain_file(
            "", 'set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "")\n')
        self.assertEqual(program, {"13.0"})
        self.assertIn("Using macOS 13.0 for the dependencies of `app`, as for itself", built.err)
        self.assertIn({"13.0"}, self.libraries())

    def test_a_toolchain_file_that_is_added_is_not_another_compiler(self):
        # CMake, which looks with the file, gives Apple's compiler a longer version than mud does.
        proj = self.app()
        self.assertOk(self.mud("build", cwd=proj))
        (proj / "mac.cmake").write_text("set(CMAKE_SYSTEM_NAME Darwin)\n", encoding="utf-8")
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        (proj / "mud.toml").write_text(text.replace("[cmake]\n", '[cmake]\ntoolchain = "mac.cmake"\n'), encoding="utf-8")
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertIn("Using the toolchain file", built.err)
        self.assertNotIn("in place of", built.err)

    def test_an_exfat_disk_holds_a_project_and_not_the_home(self):
        image, disk = self.tmp / "exfat.dmg", self.tmp / "disk"
        disk.mkdir()
        self.tool("hdiutil", "create", "-quiet", "-size", "40m", "-fs", "ExFAT", "-volname", "MUDTEST", str(image))
        self.tool("hdiutil", "attach", "-quiet", "-nobrowse", "-mountpoint", str(disk), str(image))
        try:  # and not a cleanup: those run after the folder that holds the disk is removed
            self.on_exfat(disk)
        finally:
            self.tool("hdiutil", "detach", "-quiet", "-force", str(disk))

    def on_exfat(self, disk):
        self.assertOk(self.mud("new", "app", cwd=disk))
        built = self.mud("build", cwd=disk / "app")
        self.assertOk(built)
        self.assertNotIn("warning:", built.err)
        self.assertFalse((disk / "app" / ".mud.old").exists())
        if not (disk / "app" / "._mud.toml").exists():
            self.skipTest("macOS gives the files of this process no attributes")
        refused = self.mud("build", cwd=disk / "app", env={**self.env(), "MUD_HOME": str(disk / "home")})
        self.assertEqual(refused.code, 1, msg=repr(refused))
        self.assertIn("macOS writes a file of its own (`._<name>`) beside each file on that disk", refused.err)
        self.assertIn("set MUD_HOME to a folder on a disk with the format APFS", refused.err)

    def test_a_build_with_the_toolchain_flag_has_a_target_of_its_own(self):
        proj = self.app('if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)\n'
                        '  set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "" FORCE)\nendif()\n')
        # One file leaves the choice to the project, the other makes it.
        # CMake reads it after the lines before project(), so it needs FORCE to have the last word.
        (proj / "mac.cmake").write_text("set(CMAKE_SYSTEM_NAME Darwin)\n", encoding="utf-8")
        (proj / "old.cmake").write_text(
            "set(CMAKE_SYSTEM_NAME Darwin)\nset(CMAKE_OSX_DEPLOYMENT_TARGET 12.0 CACHE STRING \"\" FORCE)\n",
            encoding="utf-8")
        said = "Using macOS 13.0 for the dependencies of `app`"
        for name, version, follows in (("mac", "13.0", True), ("old", "12.0", False)):
            with self.subTest(name):
                built = self.mud("build", "--toolchain", f"{name}.cmake", cwd=proj)
                self.assertOk(built)
                self.assertEqual(self.built_for(proj / f".mud/targets/{name}/build/dev/app"), {version})
                self.assertIn({version}, self.libraries())
                (self.assertIn if follows else self.assertNotIn)(said, built.err)
        # The project's own build is beside them, and going between them builds nothing again.
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self.built_for(proj / ".mud/build/dev/app"), {"13.0"})
        for args in ((), ("--toolchain", "mac.cmake"), ("--toolchain", "old.cmake")):
            again = self.mud("build", *args, cwd=proj)
            self.assertOk(again)
            self.assertNotIn("Configuring", again.err)
            self.assertNotIn("for the dependencies of", again.err)

    def test_a_shared_library_follows_the_project_too(self):
        url, rev = self.lib_repo("sh-otter")
        self.registry({"otter": {"version": "1.4.2", "git": url, "rev": rev}})
        proj = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'otter = { version = "*", options = { BUILD_SHARED_LIBS = true } }\n\n[cmake]\n'
                        'options = { CMAKE_OSX_DEPLOYMENT_TARGET = "13.0", '
                        'CMAKE_OSX_ARCHITECTURES = "arm64;x86_64" }\n',
            "src/main.cpp": OTTER_MAIN})
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, SHARED)
        self.assertIn("Using macOS 13.0 on arm64 and x86_64 for the dependencies of `app`", ran.err)
        # The library that the program loads, not only one in the store.
        program = proj / ".mud/build/dev/bin/app"
        folders = [line.split()[1] for line in self.tool("otool", "-l", str(program)).splitlines()
                   if line.split()[:1] == ["path"]]
        (library,) = {file.resolve() for folder in folders for file in Path(folder).glob("*otter*.dylib")}
        self.assertEqual(self.built_for(library), {"13.0"})
        self.assertEqual(set(self.tool("lipo", "-archs", str(library)).split()), {"arm64", "x86_64"})

    def test_a_universal_project_gets_universal_libraries(self):
        proj = self.app('set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "")\n')
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertIn("Using arm64 and x86_64 for the dependencies of `app`", built.err)
        program = proj / ".mud/build/dev/app"
        self.assertEqual(set(self.tool("lipo", "-archs", str(program)).split()), {"arm64", "x86_64"})

    def test_a_library_with_its_own_script_is_refused_in_a_universal_project(self):
        url, rev = self.lib_repo("be-commands")
        self.registry({"be-commands": {"version": "1.0.0", "git": url, "rev": rev,
                                       "build": "commands", "commands": commands()}})
        proj = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nbe-commands = "1.0.0"\n\n'
                        '[cmake]\noptions = { CMAKE_OSX_ARCHITECTURES = "arm64;x86_64" }\n',
            "src/main.c": "int main(void) { return 0; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertFailed(res)
        self.assertIn("error: `be-commands` is built by its own script, for this machine's processor "
                      "alone, and the project is built for arm64 and x86_64", res.err)
        self.assertIn("help: take CMAKE_OSX_ARCHITECTURES out of the project's settings", res.err)

    def test_an_updated_sdk_builds_the_libraries_again_and_says_why(self):
        def ask(*args):
            return self.tool("xcrun", *args).strip()

        real = os.path.realpath(ask("--show-sdk-path"))
        developer = "Platforms/MacOSX.platform/Developer/SDKs/MacOSX*.sdk"
        others = {os.path.realpath(sdk) for sdk in
                  glob.glob("/Library/Developer/CommandLineTools/SDKs/MacOSX*.sdk")
                  + glob.glob("/Applications/Xcode*.app/Contents/Developer/" + developer)} - {real}
        if not others:
            self.skipTest("this machine has one SDK")

        # `xcrun` names the SDK by a link, which the update of the command line tools moves.
        link = self.tmp / "MacOSX.sdk"
        link.symlink_to(real)
        said = self.tmp / "version"
        said.write_text("1.0\n", encoding="utf-8")
        xcrun = self.make_project("bin", {"xcrun": (
            '#!/bin/sh\ncase "$*" in\n'
            f"--show-sdk-path) echo '{link}' ;;\n--show-sdk-version) cat '{said}' ;;\n"
            '*) exec /usr/bin/xcrun "$@" ;;\nesac\n')}) / "xcrun"
        xcrun.chmod(0o755)
        env = self.env()
        env["PATH"] = f"{xcrun.parent}:{env['PATH']}"
        proj = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\nalpha = "1.0.0"\n',
            "src/main.c": MAIN_C})
        self.assertOk(self.mud("build", cwd=proj, env=env))
        same = self.mud("build", cwd=proj, env=env)
        self.assertOk(same)
        self.assertNotIn("Configuring", same.err)
        self.assertEqual(len(self.entries("alpha")), 1)

        link.unlink()
        link.symlink_to(sorted(others)[-1])
        said.write_text("1.1\n", encoding="utf-8")
        updated = self.mud("build", cwd=proj, env=env)
        self.assertOk(updated)
        self.assertRegex(updated.err, r"Using (.*) with the macOS SDK 1\.1 in place of \1 with the "
                                      r"macOS SDK 1\.0\n")
        self.assertEqual(len(self.entries("alpha")), 2)


@unittest.skipUnless(sys.platform == "darwin", "Objective-C is built with Apple's compilers")
class ObjectiveC(MudTestCase):
    def test_a_file_that_mud_leaves_out_is_named_when_its_symbols_are_missing(self):
        proj = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n',
            "src/main.cpp": "int length();\nint main() { return length() == 4 ? 0 : 1; }\n",
            "src/length.mm": "#import <Foundation/Foundation.h>\n"
                             'int length() { return (int)[@"four" length]; }\n'})
        res = self.mud("build", cwd=proj)
        self.assertFailed(res)
        self.assertIn("help: `src/length.mm` is not compiled, because it is Objective-C: add it in "
                      "build.cmake, with enable_language(OBJCXX) and target_sources()", res.err)

        # As docs/cross-compile.md writes it.
        (proj / "build.cmake").write_text(
            "enable_language(OBJCXX)\n"
            'target_sources(bin_app PRIVATE "${MUD_PROJECT_DIR}/src/length.mm")\n'
            'target_link_libraries(bin_app PRIVATE "-framework Foundation")\n', encoding="utf-8")
        self.assertOk(self.mud("run", cwd=proj))


@unittest.skipUnless(sys.platform == "darwin", "the macOS SDK has a zlib")
class LibraryOfTheSdk(MudTestCase):
    def test_header_and_library_are_both_the_stores_after_mud_add(self):
        """The compiler finds the SDK's zlib.h and the linker its libz.tbd without a lookup."""
        self.lib_repo("alpha")
        rev = self.lib_commit("alpha", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(zlib LANGUAGES C)\n"
                              "add_library(z STATIC z.c)\n"
                              "install(TARGETS z EXPORT zlib-config ARCHIVE DESTINATION lib)\n"
                              "install(FILES zlib.h DESTINATION include)\n"
                              "install(EXPORT zlib-config NAMESPACE zlib:: DESTINATION lib/cmake/zlib)\n",
            "zlib.h": '#define ZLIB_VERSION "store"\nconst char *zlibVersion(void);\n',
            "z.c": '#include "zlib.h"\nconst char *zlibVersion(void) { return ZLIB_VERSION; }\n'})
        self.registry({"zlib": {"version": "9.0.0", "git": (self.tmp / "libs/alpha").as_uri(), "rev": rev}})
        for name, find in (("found", "find_library(Z z REQUIRED)"), ("named", "set(Z -lz)")):
            for kind, machine in (("open", 'from-machine = ["*"]\n'), ("isolated", "")):
                with self.subTest(f"{name} {kind}"):
                    manifest = ('[package]\nname = "app"\nversion = "0.1.0"\n\n[cmake]\n'
                                'root = "CMakeLists.txt"\n' + machine)
                    proj = self.make_project(f"{name}-{kind}", {
                        "mud.toml": manifest,
                        "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C)\n"
                                          f"{find}\nadd_executable(app main.c)\n"
                                          "target_link_libraries(app PRIVATE ${Z})\n",
                        "main.c": "#include <stdio.h>\n#include <zlib.h>\nint main(void) {\n"
                                  '  printf("%s %s\\n", ZLIB_VERSION, zlibVersion());\n  return 0;\n}\n'})
                    before = self.mud("run", cwd=proj)
                    self.assertOk(before)
                    header, library = before.out.split()
                    self.assertEqual(header, library)
                    self.assertNotEqual(header, "store")
                    self.assertOk(self.mud("add", "zlib", cwd=proj))
                    after = self.mud("run", cwd=proj)
                    self.assertOk(after)
                    self.assertEqual(after.out, "store store\n")
