"""What a dependency's own build finds when the machine has a copy of the same library: a library
linked by its name, a pkg-config module, git. docs/contracts/interception.md, "What the hook cannot
see"."""

import os
import shlex
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

import mudtest
from mudtest import MudTestCase

HEAD = "cmake_minimum_required(VERSION 3.20)\nproject({name} VERSION 1.0 LANGUAGES C)\n"
INSTALL = """
install(TARGETS {targets} EXPORT {name}Targets ARCHIVE DESTINATION lib)
install(EXPORT {name}Targets NAMESPACE {name}:: FILE {name}Config.cmake DESTINATION lib/cmake/{name})
"""
PC = """\
prefix={prefix}
Name: tern
Description: {of}
Version: {version}
Cflags: -I${{prefix}}/include
Libs: -L${{prefix}}/lib -ltern
"""
# The library is called otherwise than its target, as libssl is OpenSSL::SSL, so that nothing but
# the linker can tell what `tern` is.
TERN = {
    "CMakeLists.txt": HEAD.format(name="tern")
    + "add_library(wing STATIC tern.c)\nset_target_properties(wing PROPERTIES OUTPUT_NAME tern)\n"
    + INSTALL.format(name="tern", targets="wing")
    + 'configure_file(tern.pc.in tern.pc @ONLY)\n'
    'install(FILES "${CMAKE_CURRENT_BINARY_DIR}/tern.pc" DESTINATION lib/pkgconfig)\n',
    "tern.pc.in": PC.format(prefix="@CMAKE_INSTALL_PREFIX@", of="the store's", version="1.0"),
    "tern.c": "int tern_origin(void) { return 66; }\nint tern_of_the_store(void) { return 1; }\n",
}
# `user` holds what its own program, linked while it is built, was told, and asks again itself.
USER = """
add_executable(ask ask.c)
target_link_libraries(ask PRIVATE {link})
add_custom_command(OUTPUT asked.h COMMAND ask > asked.h)
add_library(user STATIC user.c "${{CMAKE_CURRENT_BINARY_DIR}}/asked.h")
target_include_directories(user PRIVATE "${{CMAKE_CURRENT_BINARY_DIR}}")
target_link_libraries(user PUBLIC {link})
"""


# mud's own answers a dependency's build, whatever the machine has; not a CMake build on Windows.
HAS_PKG_CONFIG = os.name != "nt"


class DependencyLookups(MudTestCase):
    def repo(self, name, files):
        folder = self.make_project(Path("libs") / name, files)
        self._git(folder, "init", "--quiet")
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", name)
        self._git(folder, "tag", "v1.0")
        return {
            "version": "1.0", "git": folder.as_uri(), "rev": self._git(folder, "rev-parse", "HEAD")
        }

    def user(self, name, cmake, link):
        """The library `name`, whose CMakeLists.txt is `cmake` and then USER with `link`."""
        return self.repo(name, {
            "CMakeLists.txt": HEAD.format(name=name) + cmake
            + USER.format(link=link).replace("user ", f"{name} ").replace("(user", f"({name}")
            + INSTALL.format(name=name, targets=name),
            "ask.c": "#include <stdio.h>\nint tern_origin(void);\n"
                     'int main(void) { printf("#define ASKED %d\\n", tern_origin()); return 0; }\n',
            "user.c": '#include "asked.h"\nint tern_origin(void);\n'
                      f"int {name}(void) {{ return ASKED * 100 + tern_origin(); }}\n",
        })

    def app(self, name, library):
        return self.make_project(name, {
            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                        f'[dependencies]\n{library} = "1.0"\n',
            "src/main.c": f"#include <stdio.h>\nint {library}(void);\n"
                          f'int main(void) {{ printf("%d\\n", {library}()); return 0; }}\n',
        })

    def machine(self):
        """A machine with its own tern, which says 7, in a folder its linker searches by itself."""
        prefix = self.make_project("machine", {
            "tern.c": "int tern_origin(void) { return 7; }\n",
            "lib/pkgconfig/tern.pc": PC.format(
                prefix=(self.tmp / "machine").as_posix(), of="the machine's", version="9.0"),
        })
        env = self.env()
        real = shutil.which(env.get("CC") or "cc")
        subprocess.run([real, "-c", "tern.c", "-o", "tern.o"], cwd=prefix, check=True)
        subprocess.run(["ar", "rcs", "lib/libtern.a", "tern.o"], cwd=prefix, check=True)
        for variable, compiler in (("CC", real), ("CXX", shutil.which(env.get("CXX") or "c++"))):
            wrapper = prefix / "bin" / Path(compiler).name
            wrapper.parent.mkdir(exist_ok=True)
            wrapper.write_text(
                "#!/bin/sh\n"
                'for word in "$@"; do\n'
                f'  case "$word" in -c|-E|-dM|--version) exec {shlex.quote(compiler)} "$@";; esac\n'
                "done\n"
                f'exec {shlex.quote(compiler)} "$@" -L{shlex.quote(str(prefix / "lib"))}\n',
                encoding="utf-8")
            wrapper.chmod(0o755)
            env[variable] = str(wrapper)
        return env

    @unittest.skipIf(os.name == "nt", "its linker has no folders of the machine's libraries")
    def test_a_library_linked_by_its_name(self):
        check = ("include(CheckLibraryExists)\n"
                 'check_library_exists(tern tern_of_the_store "" STORE_TERN)\n'
                 'if(NOT STORE_TERN)\n  message(FATAL_ERROR "the machine\'s tern")\nendif()\n')
        users = {
            "named": ("", "tern"),
            "flag": ("", "-ltern"),
            "checked": (check, "tern"),
            # A library that sets the linker's flags anew.
            "flags": ('set(CMAKE_EXE_LINKER_FLAGS "")\n', "tern"),
        }
        if HAS_PKG_CONFIG:
            users["module"] = (
                "find_package(PkgConfig REQUIRED)\npkg_check_modules(TERN REQUIRED tern)\n",
                "${TERN_LIBRARIES}")
        entries = {"tern": self.repo("tern", TERN)}
        for name, (cmake, link) in users.items():
            entries[name] = {**self.user(name, cmake, link), "deps": ["tern"]}
        self.registry(entries)
        env = self.machine()
        for name in users:
            with self.subTest(name):
                ran = self.mud("run", cwd=self.app(f"app-{name}", name), env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, "6666\n", msg=repr(ran))

        # A project's own CMake, which links the library alone and with it the name `tern`.
        project = self.make_project("wrapped", {
            "CMakeLists.txt": HEAD.format(name="wrapped") + "find_package(named REQUIRED)\n"
                              "add_executable(wrapped main.c)\n"
                              "target_link_libraries(wrapped PRIVATE named::named)\n",
            "main.c": "#include <stdio.h>\nint named(void);\n"
                      'int main(void) { printf("%d\\n", named()); return 0; }\n',
            "mud.toml": '[package]\nname = "wrapped"\nversion = "0.1.0"\n\n'
                        '[cmake]\nroot = "CMakeLists.txt"\n\n[dependencies]\nnamed = "1.0"\n',
        })
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "6666\n", msg=repr(ran))

    @unittest.skipIf(os.name == "nt", "its linker has no folders of the machine's libraries")
    def test_a_library_linked_by_its_name_where_no_hook_is(self):
        """A CMake build that the library's build starts itself, and a `commands` recipe."""
        nested = self.user("nested", "", "tern")
        inner = Path(self.tmp) / "libs" / "nested"
        files = {f"inner/{file.name}": file.read_text(encoding="utf-8")
                 for file in inner.iterdir() if file.is_file()}
        outer = HEAD.format(name="outer") + (
            "include(ExternalProject)\n"
            'ExternalProject_Add(inner SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/inner"\n'
            '  CMAKE_ARGS "-DCMAKE_INSTALL_PREFIX=${CMAKE_INSTALL_PREFIX}"\n'
            '  "-DCMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}"\n'
            '  INSTALL_COMMAND "")\n'
            'install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/inner-prefix/src/inner-build/'
            'cmake_install.cmake")\n')
        # What autotools make of LDFLAGS, and a check of configure's.
        made = {
            "configure": "set -e\n"
                         "echo 'int tern_of_the_store(void); int main(void) { return !"
                         "tern_of_the_store(); }' > check.c\n"
                         "$CC $CFLAGS $LDFLAGS check.c -ltern -o check\n./check\n"
                         'echo "CC = $CC" > Makefile\necho "CFLAGS = $CFLAGS" >> Makefile\n'
                         'echo "LDFLAGS = $LDFLAGS" >> Makefile\necho "S = $1" >> Makefile\n'
                         'cat "$1/Makefile.in" >> Makefile\n',
            "Makefile.in":
                "libmade.a:\n"
                "\t$(CC) $(CFLAGS) $(LDFLAGS) $(S)/ask.c -o ask -ltern\n\t./ask > asked.h\n"
                "\t$(CC) $(CFLAGS) -I. -c $(S)/made.c -o made.o\n\tar rcs libmade.a made.o\n"
                "install:\n\tmkdir -p $(DESTDIR)$(P)/lib $(DESTDIR)$(P)/include\n"
                "\tcp libmade.a $(DESTDIR)$(P)/lib/\n\tcp $(S)/made.h $(DESTDIR)$(P)/include/\n",
            "ask.c": files["inner/ask.c"],
            "made.h": "int made(void);\n",
            "made.c": '#include "asked.h"\nint made(void) { return ASKED; }\n',
        }
        recipe = {
            "tools": ["sh", "make"], "deps": ["tern"],
            "configure": [["sh", "{source}/configure", "{source}"]],
            "build": [["make", "libmade.a"]],
            "install": [["make", "install", "P={prefix}"]],
        }
        self.registry({
            "tern": self.repo("tern", TERN),
            "nested": {**self.repo("outer", {"CMakeLists.txt": outer, **files}),
                       "deps": ["tern"], "find": ["nested"]},
            "made": {**self.repo("made", made), "build": "commands", "commands": recipe},
        })
        self.assertEqual(nested["version"], "1.0")
        env = self.machine()
        for name, said in (("nested", "6666\n"), ("made", "66\n")):
            with self.subTest(name):
                ran = self.mud("run", cwd=self.app(f"app-{name}", name), env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, said, msg=repr(ran))

    @unittest.skipUnless(HAS_PKG_CONFIG, "needs pkg-config")
    def test_a_library_that_points_pkg_config_at_the_machine(self):
        """As libwebsockets does, which puts Homebrew's folder first on CMAKE_PREFIX_PATH."""
        env = self.machine()
        machine = (self.tmp / "machine").as_posix()
        pc = self.tmp / "machine" / "lib" / "pkgconfig"
        shutil.copy(pc / "tern.pc", pc / "gull.pc")
        lookups = (
            "find_package(PkgConfig REQUIRED)\npkg_check_modules(TERN REQUIRED tern)\n"
            "pkg_check_modules(GULL QUIET gull)\n"
            'if(NOT TERN_VERSION STREQUAL "1.0" OR GULL_FOUND)\n'
            '  message(FATAL_ERROR "tern ${TERN_VERSION}, gull ${GULL_VERSION} of the machine")\n'
            "endif()\n")
        # Without CMake's FindPkgConfig: the program by its bare name, and one looked up.
        asks = (f'set(ENV{{{{PKG_CONFIG_PATH}}}} "{pc.as_posix()}")\n'
                'execute_process(COMMAND {program} --modversion tern OUTPUT_VARIABLE version\n'
                '  OUTPUT_STRIP_TRAILING_WHITESPACE)\n'
                'execute_process(COMMAND {program} --exists gull RESULT_VARIABLE gull)\n'
                'if(NOT version STREQUAL "1.0" OR gull EQUAL 0)\n'
                '  message(FATAL_ERROR "tern ${{version}}, gull ${{gull}} of the machine")\nendif()\n')
        users = {
            "bare": asks.format(program="pkg-config"),
            "searched": "find_program(MY_PKG_CONFIG pkg-config REQUIRED)\n"
                        + asks.format(program="${MY_PKG_CONFIG}"),
            "prefixed": f'list(PREPEND CMAKE_PREFIX_PATH "{machine}")\n',
            "exported": f'set(ENV{{PKG_CONFIG_PATH}} "{pc.as_posix()}")\n',
            "replaced": f'set(ENV{{PKG_CONFIG_LIBDIR}} "$ENV{{PKG_CONFIG_LIBDIR}}:{pc.as_posix()}")\n',
        }
        entries = {"tern": self.repo("tern", TERN)}
        for name, cmake in users.items():
            entries[name] = {
                **self.user(name, cmake + lookups, "${TERN_LINK_LIBRARIES}"), "deps": ["tern"]}
        self.registry(entries)
        env["MUD_REGISTRY"] = self.env()["MUD_REGISTRY"]
        for name in users:
            with self.subTest(name):
                ran = self.mud("run", cwd=self.app(f"app-{name}", name), env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, "6666\n", msg=repr(ran))

    @unittest.skipIf(os.name == "nt", "the platform has no .pc files there")
    def test_a_folder_of_the_machine_stands_for_the_platforms_files_in_it(self):
        """As Debian's DBus1Config.cmake, which asks for dbus-1 with that one folder: Qt found no
        D-Bus, and CMake then read the file a second time."""
        program = self.tmp / "bin" / "pkg-config"
        program.parent.mkdir()
        program.symlink_to(Path(mudtest.MUD_BINARY).resolve())
        system, entry = self.home / "pkgconfig" / "system", self.home / "store" / "x" / "pc"
        machine = self.tmp / "machine"
        for folder, version in ((machine, "9.0"), (entry, "2.0"), (system, "1.0")):
            folder.mkdir(parents=True)
            (folder / "dbus-1.pc").write_text(
                f"Name: dbus-1\nDescription: D-Bus\nVersion: {version}\n", encoding="utf-8")

        def version(*folders):
            env = {**self.env(), "MUD_PKG_CONFIG_ROOTS": str(self.home),
                   "PKG_CONFIG_PATH": str(machine),
                   "PKG_CONFIG_LIBDIR": os.pathsep.join(map(str, folders))}
            return subprocess.run([program, "--modversion", "dbus-1"], env=env,
                                  capture_output=True, text=True).stdout.strip()

        self.assertEqual(version(machine), "1.0")
        self.assertEqual(version(machine, entry), "2.0")
        shutil.rmtree(system)
        self.assertEqual(version(machine), "")

    def test_a_populate_that_got_nothing_builds_no_entry(self):
        """Its source is a command, which mud cannot run for it. CMake only warns, and an entry
        without the content would be used by every project from then on."""
        part = self.repo("part", {"part.h": "#define PART 8\n"})
        self.registry({"whole": self.repo("whole", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(whole C)\n"
            "include(FetchContent)\n"
            "FetchContent_Declare(part DOWNLOAD_COMMAND\n"
            '  "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/data" <SOURCE_DIR>)\n'
            "FetchContent_Populate(part)\n"
            "add_library(whole STATIC whole.c)\n"
            'if(EXISTS "${part_SOURCE_DIR}/part.h")\n'
            "  target_compile_definitions(whole PRIVATE HAVE_PART)\n"
            '  target_include_directories(whole PRIVATE "${part_SOURCE_DIR}")\nendif()\n'
            + INSTALL.format(name="whole", targets="whole"),
            "whole.c": "#ifdef HAVE_PART\n#include <part.h>\n#else\n#define PART 0\n#endif\n"
                       "int whole(void) { return PART; }\n",
        })})
        app = self.app("app-whole", "whole")
        built = self.mud("build", cwd=app)
        self.assertFailed(built)
        self.assertErrorFormat(built, require_help=True)
        self.assertIn("error: `whole` is configured without a download mud stopped: `part` with "
                      "FetchContent_Populate, at CMakeLists.txt:6", built.err, msg=repr(built))
        self.assertIn("pin a source for `part` with `vendor`", built.err, msg=repr(built))
        self.assertEqual(self.entries("whole"), [])

        # What the help says.
        manifest = app / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace(
            'whole = "1.0"', 'whole = { version = "1.0", vendor = { part = { git = "%s", rev = "%s" '
            "} } }" % (part["git"], part["rev"])), encoding="utf-8")
        ran = self.mud("run", cwd=app)
        self.assertOk(ran)
        self.assertEqual(ran.out, "8\n", msg=repr(ran))

    def test_a_package_that_gives_no_reason(self):
        """Its config file says it is not found and nothing else, and what is installed besides
        makes no package."""
        self.registry({"mute": self.repo("mute", {
            "CMakeLists.txt": HEAD.format(name="mute")
            + "add_library(one STATIC mute.c)\nadd_library(two STATIC mute.c)\n"
            "install(TARGETS one two DESTINATION lib)\ninstall(FILES mute.h DESTINATION include)\n"
            "install(FILES MuteConfig.cmake DESTINATION lib/cmake/Mute)\n",
            "mute.c": "int mute(void) { return 0; }\n",
            "mute.h": "int mute(void);\n",
            "MuteConfig.cmake": "set(Mute_FOUND FALSE)\n",
        })})
        built = self.mud("build", cwd=self.app("app-mute", "mute"))
        self.assertFailed(built)
        self.assertErrorFormat(built, require_help=True)
        self.assertIn("its CMake package `Mute` cannot be used: find_package does not find it, "
                      "and its config file does not say why", built.err, msg=repr(built))

    def test_a_config_that_computes_a_folder_of_the_machine(self):
        """No text of the file holds the path, and its users get it all the same."""
        machine = self.make_project("machine", {"include/tern.h": ""})
        hidden = (machine / "include").as_posix().replace("/", "@")
        self.registry({"sly": self.repo("sly", {
            "CMakeLists.txt": HEAD.format(name="sly") + "add_library(sly STATIC sly.c)\n"
            "install(TARGETS sly EXPORT slyTargets DESTINATION lib)\n"
            "install(EXPORT slyTargets NAMESPACE sly:: DESTINATION lib/cmake/sly)\n"
            'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/slyConfig.cmake"\n'
            f'  "string(REPLACE \\"@\\" \\"/\\" dir \\"{hidden}\\")\\n"\n'
            '  "set(SLY_INCLUDE_DIRS \\"\\${dir}\\")\\n"\n'
            '  "include(\\"\\${CMAKE_CURRENT_LIST_DIR}/slyTargets.cmake\\")\\n")\n'
            'install(FILES "${CMAKE_CURRENT_BINARY_DIR}/slyConfig.cmake" DESTINATION lib/cmake/sly)\n',
            "sly.c": "int sly(void) { return 0; }\n"})})
        failed = self.mud("build", cwd=self.app("app-sly", "sly"))
        self.assertFailed(failed)
        message, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`sly` picked up", message)
        self.assertIn("from the machine (SLY_INCLUDE_DIRS)", message)
        self.assertEqual(self.entries("sly"), [])

    def test_git_by_a_bare_find_program(self):
        """As rapidyaml does. The git mud itself runs, and no other program of the user's PATH."""
        suffix = ".exe" if os.name == "nt" else ""
        other = self.make_project("other", {f"bin/mudtest_other{suffix}": ""})
        (other / "bin" / f"mudtest_other{suffix}").chmod(0o755)
        asks = self.repo("asks", {
            "CMakeLists.txt": HEAD.format(name="asks")
            + "find_program(GIT git REQUIRED)\n"
            'execute_process(COMMAND "${GIT}" --version OUTPUT_VARIABLE version)\n'
            "find_program(OTHER mudtest_other)\n"
            'if(NOT version MATCHES "^git version" OR OTHER)\n'
            '  message(FATAL_ERROR "${GIT}: ${version}, ${OTHER}")\n'
            "endif()\n"
            "add_library(asks STATIC asks.c)\n" + INSTALL.format(name="asks", targets="asks"),
            "asks.c": "int asks(void) { return 5; }\n",
        })
        self.registry({"asks": asks})
        env = self.env()
        env["PATH"] = str(other / "bin") + os.pathsep + env["PATH"]
        ran = self.mud("run", cwd=self.app("app-asks", "asks"), env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "5\n")
        [entry] = self.entries("asks")
        self.assertIn("GIT", [tool["entry"] for tool in entry.meta["tools_used"]])


class AHomeWithASpace(MudTestCase):
    """Every folder of the store has a space in its path."""

    repo = DependencyLookups.repo
    user = DependencyLookups.user
    app = DependencyLookups.app

    def setUp(self):
        super().setUp()
        self.home = self.tmp / "mud home"
        self.home.mkdir()

    def test_a_library_that_links_another_of_the_store(self):
        """Its own program too: GNU's linker names the files it read for Ninja without a sign for
        the space."""
        # pkg-config's program, whose path is a command line in PKG_CONFIG; and a folder that the .pc
        # file does not quote, which the machines' own pkg-config splits at its space.
        lookup = ("find_package(PkgConfig REQUIRED)\n"
                  "pkg_check_modules(TERN REQUIRED tern)\n"
                  'if(NOT EXISTS "${TERN_LIBRARY_DIRS}/libtern.a")\n'
                  '  message(FATAL_ERROR "${TERN_LIBRARY_DIRS}")\nendif()\n',
                  "${TERN_LINK_LIBRARIES}") if HAS_PKG_CONFIG else ("find_package(tern REQUIRED)\n",
                                                             "tern::wing")
        self.registry({"tern": self.repo("tern", TERN),
                       "asks": {**self.user("asks", *lookup), "deps": ["tern"]}})
        ran = self.mud("run", cwd=self.app("app", "asks"))
        self.assertOk(ran)
        self.assertEqual(ran.out, "6666\n", msg=repr(ran))

    @unittest.skipIf(os.name == "nt", "a script for a Unix shell")
    def test_a_configure_script_that_takes_no_space(self):
        """As every one automake makes."""
        self.registry({"made": {
            **self.repo("made", {"configure": "case $0 in *' '*) echo unsafe srcdir value; exit 1;; esac\n"}),
            "build": "commands",
            "commands": {"tools": ["sh"], "configure": [["sh", "{source}/configure"]],
                         "build": [["sh", "-c", "true"]], "install": [["sh", "-c", "true"]]}}})
        failed = self.mud("build", cwd=self.app("app", "made"))
        self.assertFailed(failed)
        _, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("has a space in its path", help_line)
        self.assertIn("set MUD_HOME to a folder without one", help_line)


if __name__ == "__main__":
    unittest.main()
