"""End-to-end tests of moving a library from the machine to mud: after `mud add`, every way a
project can look the library up reaches the store's copy, and mud says where each package really
comes from. docs/contracts/wrapped.md, "Where a package comes from"."""

import os
import shutil
import subprocess
import sys
import unittest

from mudtest import MudTestCase

HEAD = "cmake_minimum_required(VERSION 3.20)\nproject(app LANGUAGES C CXX)\n"
MAIN = '#include <tern.h>\n#include <cstdio>\nint main() { std::printf("%d\\n", tern_origin()); }\n'
APP = "add_executable(app main.cpp)\n"

FIND_MODULE = """\
find_library({name}_LIBRARY NAMES tern_of_the_machine tern)
find_path({name}_INCLUDE_DIR tern.h)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args({find} DEFAULT_MSG {name}_LIBRARY {name}_INCLUDE_DIR)
set({name}_LIBRARIES "${{{name}_LIBRARY}}")
set({name}_INCLUDE_DIRS "${{{name}_INCLUDE_DIR}}")
"""

PC = """\
prefix={prefix}
Name: {name}
Description: the machine's
Version: {version}
Cflags: -I${{prefix}}/include
Libs: -L${{prefix}}/lib -l{library}
"""


def said(completed, verb):
    return [line.strip() for line in completed.err.splitlines() if line.strip().startswith(verb)]


def has_pkg_config():
    # mud brings one on macOS; the others have the system's.
    return sys.platform == "darwin" or shutil.which("pkg-config") is not None


class MoveOver(MudTestCase):
    def setUp(self):
        super().setUp()
        url, rev = self.lib_repo("mv-tern", tag="v1", branch="main")
        self.index = {"tern": {"version": "1.3.18", "git": url, "tag": "v1", "rev": rev}}
        self.registry(self.index)

    def machine(self):
        """The environment of a machine with its own tern, which says 7: as an installed library,
        header, CMake package and pkg-config modules."""
        decoy = self.make_project("decoy", {
            "CMakeLists.txt": HEAD.replace("app", "decoy") +
                              "add_library(tern STATIC tern.c)\n"
                              "add_library(tern_of_the_machine STATIC tern.c)\n",
            "tern.c": "int tern_origin(void) { return 7; }\n"})
        self.assertOk(self.mud("build", cwd=decoy))
        prefix = self.make_project("machine", {
            "include/tern.h": "#define TERN_OF_THE_MACHINE\n" + (
                self.tmp / "libs" / "mv-tern" / "tern.h").read_text(encoding="utf-8"),
            "lib/cmake/tern/tern-config.cmake":
                "add_library(tern::tern UNKNOWN IMPORTED)\n"
                "file(GLOB location ${CMAKE_CURRENT_LIST_DIR}/../../*tern.*)\n"
                "set_target_properties(tern::tern PROPERTIES IMPORTED_LOCATION ${location}\n"
                "  INTERFACE_INCLUDE_DIRECTORIES ${CMAKE_CURRENT_LIST_DIR}/../../../include)\n"
                "set(tern_FOUND TRUE)\n",
        })
        for file in (decoy / ".mud" / "build" / "dev").iterdir():
            if file.suffix in (".a", ".lib"):
                shutil.copy(file, prefix / "lib" / file.name)
        for name in ("tern", "libtern"):
            path = prefix / "lib" / "pkgconfig" / f"{name}.pc"
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(PC.format(prefix=prefix.as_posix(), name=name, version="1.3.17",
                                      library="tern"), encoding="utf-8")
        self.prefix = prefix
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(prefix)
        env["PKG_CONFIG_PATH"] = str(prefix / "lib" / "pkgconfig")
        return env

    def rows(self, project, env):
        status = self.mud("status", cwd=project, env=env)
        self.assertOk(status)
        rows = {line.split()[0]: line for line in status.out.splitlines()[1:]}
        rows.pop("PkgConfig", None)  # the tool, which is the platform's
        return rows

    def moves(self, env, name, cmake, files=None, listed=True):
        """The project builds with the machine's tern, and after `mud add tern` with the store's,
        and mud says so. Without `listed` mud does not know of the machine's tern before."""
        with self.subTest(name):
            project = self.make_project(
                name, {"CMakeLists.txt": HEAD + cmake, "main.cpp": MAIN, **(files or {})})
            before = self.mud("run", cwd=project, env=env)
            self.assertOk(before)
            self.assertEqual(before.out, "7\n", msg=repr(before))
            if listed:
                self.assertIn("Using 1 package from this machine", before.err, msg=repr(before))
                rows = self.rows(project, env)
                self.assertEqual(len(rows), 1, msg=rows)
                self.assertIn("not isolated", next(iter(rows.values())))
                self.assertIn("mud add tern", next(iter(rows.values())))

            self.assertOk(self.mud("add", "tern", cwd=project, env=env))
            after = self.mud("run", cwd=project, env=env)
            self.assertOk(after)
            self.assertEqual(after.out, "66\n", msg=repr(after))
            self.assertEqual(said(after, "warning"), [], msg=repr(after))
            self.assertIn("Using no library from this machine", after.err,
                          msg=repr(after))
            rows = self.rows(project, env)
            self.assertEqual(set(rows), {"tern"}, msg=rows)
            self.assertIn("mud store 1.3.18, isolated", rows["tern"])
            self.assertRunsAgain(project, "66\n", env)

    def test_find_package(self):
        env = self.machine()
        self.moves(env, "config", "find_package(tern CONFIG REQUIRED)\n" + APP +
                   "target_link_libraries(app PRIVATE tern::tern)\n")
        self.moves(env, "own-module",
                   "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                   "find_package(Tern MODULE REQUIRED)\n" + APP +
                   "target_link_libraries(app PRIVATE ${TERN_LIBRARIES})\n"
                   "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIRS})\n",
                   {"FindTern.cmake": FIND_MODULE.format(name="TERN", find="Tern")})

    def gadget(self):
        """The environment of the machine, which has a Gadget too, in a place of its own."""
        env = self.machine()
        self.gadgets = self.make_project("gadgets", {
            "lib/cmake/Gadget/GadgetConfig.cmake": "set(Gadget_FOUND TRUE)\n"
                                                   "set(GADGET_WAY config)\n",
            "include/gadget.h": "#define GADGET 1\n"})
        return env

    def test_an_own_module_still_reaches_the_rest_of_the_machine(self):
        env = self.gadget()
        env["CMAKE_PREFIX_PATH"] += os.pathsep + str(self.gadgets)
        project = self.make_project("own-needs", {
            "CMakeLists.txt": HEAD + "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(Tern REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE ${TERN_LIBRARIES})\n"
                              "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIRS})\n",
            "FindTern.cmake": "find_package(Gadget REQUIRED)\n"
                              "find_path(GADGET_INCLUDE_DIR gadget.h)\n"
                              "if(NOT GADGET_INCLUDE_DIR)\n"
                              '  message(FATAL_ERROR "no gadget.h")\nendif()\n' +
                              FIND_MODULE.format(name="TERN", find="Tern") +
                              "list(APPEND TERN_INCLUDE_DIRS ${GADGET_INCLUDE_DIR})\n",
            "main.cpp": "#include <gadget.h>\n" + MAIN})
        for added, value in ((False, "7\n"), (True, "66\n")):
            with self.subTest(added=added):
                if added:
                    self.assertOk(self.mud("add", "tern", cwd=project, env=env))
                ran = self.mud("run", cwd=project, env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, value, msg=repr(ran))
                self.assertEqual(said(ran, "warning"), [], msg=repr(ran))
                rows = self.rows(project, env)
                self.assertIn("gadgets", rows["Gadget"], msg=rows)
        self.assertIn("mud store 1.3.18, isolated", rows["tern"])

    def test_a_default_for_the_prefix_path_still_works(self):
        env = self.gadget()
        default = f'set(CMAKE_PREFIX_PATH "{self.gadgets.as_posix()}" CACHE PATH "Gadget is there")\n'
        head, project_call = HEAD.splitlines(keepends=True)
        rest = ("find_package(Gadget REQUIRED)\nfind_package(tern CONFIG REQUIRED)\n" + APP +
                "target_link_libraries(app PRIVATE tern::tern)\n")
        for name, cmake in (("after", head + project_call + default + rest),
                            ("before", head + default + project_call + rest)):
            with self.subTest(name):
                project = self.make_project(f"default-{name}", {"CMakeLists.txt": cmake,
                                                                "main.cpp": MAIN})
                ran = self.mud("run", cwd=project, env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, "7\n", msg=repr(ran))
                self.assertOk(self.mud("add", "tern", cwd=project, env=env))
                ran = self.mud("run", cwd=project, env=env)
                self.assertOk(ran)
                self.assertEqual(ran.out, "66\n", msg=repr(ran))
                self.assertEqual(said(ran, "warning"), [], msg=repr(ran))

    def test_the_module_a_library_brings_for_its_own_package(self):
        # libzip's package finds zstd with a module of its own, which looks for a zstd.dll and then
        # by other names: one of the machine's is not the store's business.
        env = self.machine()
        (self.prefix / "bin").mkdir()
        (self.prefix / "bin" / "tern.dll").write_text("", encoding="utf-8")
        url, _ = self.lib_repo("mv-heron")
        text = (self.tmp / "libs" / "mv-heron" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("mv-heron", {
            "CMakeLists.txt": text.replace("EXPORT HeronConfig", "EXPORT HeronTargets") +
                              "find_package(tern REQUIRED)\n"
                              "install(FILES HeronConfig.cmake Findtern.cmake DESTINATION lib/cmake/Heron)\n",
            "HeronConfig.cmake":
                "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})\n"
                "include(CMakeFindDependencyMacro)\nfind_dependency(tern)\n"
                "include(${CMAKE_CURRENT_LIST_DIR}/HeronTargets.cmake)\n",
            "Findtern.cmake":
                "find_file(TERN_DLL tern.dll PATH_SUFFIXES bin)\nset(name tern)\n"
                "if(TERN_DLL)\n  set(name tern-static)\nendif()\nfind_library(TERN_FILE NAMES ${name})\n"
                "include(FindPackageHandleStandardArgs)\n"
                "find_package_handle_standard_args(tern REQUIRED_VARS TERN_FILE)\n"})
        self.registry({**self.index, "heron": {"version": "1.0.0", "git": url, "rev": rev,
                                               "find": ["Heron"]}})
        project = self.make_project("brought", {
            "CMakeLists.txt": HEAD + "find_package(Heron REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE Heron::heron)\n",
            "main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("add", "heron", cwd=project, env=env))
        self.assertOk(self.mud("build", cwd=project, env=env))

    def test_find_commands(self):
        env = self.machine()
        # CMake logs what these commands find since 4.1.
        listed = self.cmake_version() >= (4, 1)
        build = (APP + "target_link_libraries(app PRIVATE ${TERN_LIBRARY})\n"
                 "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIR})\n")
        self.moves(env, "names", "find_library(TERN_LIBRARY NAMES tern_of_the_machine tern)\n"
                   "find_path(TERN_INCLUDE_DIR NAMES tern.h)\n" + build, listed=listed)
        self.moves(env, "short", "find_library(TERN_LIBRARY tern /nowhere DOC \"a; [b\")\n"
                   "find_file(TERN_HEADER tern.h REQUIRED)\n"
                   "get_filename_component(TERN_INCLUDE_DIR ${TERN_HEADER} DIRECTORY)\n" + build,
                   listed=listed)
        self.moves(env, "own-prefix", f"set(CMAKE_PREFIX_PATH {self.prefix.as_posix()})\n"
                   "find_library(TERN_LIBRARY NAMES tern)\nfind_path(TERN_INCLUDE_DIR tern.h)\n" +
                   build, listed=listed)

    @unittest.skipIf(os.name == "nt", "the variables are those of GCC and Clang")
    def test_no_lookup(self):
        """A header and a library in the compiler's own folders, as in /usr/include and /usr/lib."""
        env = self.machine()
        env["C_INCLUDE_PATH"] = env["CPLUS_INCLUDE_PATH"] = str(self.prefix / "include")
        env["LIBRARY_PATH"] = str(self.prefix / "lib")
        self.moves(env, "none", APP + "target_link_libraries(app PRIVATE tern)\n", {
            "main.cpp": "#include <tern.h>\n#include <cstdio>\n"
                        "#ifdef TERN_OF_THE_MACHINE\nconst int made = 7;\n#else\n"
                        "const int made = 66;\n#endif\n"
                        "int main() { std::printf(\"%d\\n\", tern_origin() == made ? made : -1); }\n"},
                   listed=False)
        # The header alone.
        project = self.make_project("header", {
            "CMakeLists.txt": HEAD + APP,
            "main.cpp": "#include <tern.h>\n#ifdef TERN_OF_THE_MACHINE\n"
                        "#error \"the machine's\"\n#endif\n"
                        "int main() {}\n"})
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        built = self.mud("build", cwd=project, env=env)
        self.assertOk(built)
        self.assertEqual(said(built, "warning"), [], msg=repr(built))
        self.assertIn("isolated: its headers, the build links no library of it",
                      self.rows(project, env)["tern"])

    def test_a_folder_with_the_headers_of_many_libraries(self):
        """The folder of a package manager, given for another library (vcpkg's, forgottenserver)."""
        env = self.machine()
        shared = f'"{self.prefix.as_posix()}/include"'
        main = ("#include <tern.h>\n#ifdef TERN_OF_THE_MACHINE\nconst int made = 7;\n#else\n"
                "const int made = 66;\n#endif\n#include <cstdio>\n"
                "int main() { std::printf(\"%d\\n\", made); }\n")
        for way, cmake in (("target", f"target_include_directories(app PRIVATE {shared})\n"),
                           ("package", "add_library(Other::other INTERFACE IMPORTED)\nset_target_properties("
                                       f"Other::other PROPERTIES INTERFACE_INCLUDE_DIRECTORIES {shared})\n"
                                       "add_library(plain INTERFACE)\ntarget_link_libraries(app PRIVATE plain Other::other)\n"),
                           ("library", f"add_library(mid INTERFACE)\ntarget_include_directories(mid "
                                       f"INTERFACE {shared})\ntarget_link_libraries(app PRIVATE mid)\n")):
            with self.subTest(way):
                project = self.make_project("shared-" + way, {
                    "CMakeLists.txt": HEAD + APP + cmake, "main.cpp": main})
                before = self.mud("run", cwd=project, env=env)
                self.assertOk(before)
                self.assertEqual(before.out, "7\n")
                self.assertOk(self.mud("add", "tern", cwd=project, env=env))
                after = self.mud("run", cwd=project, env=env)
                self.assertOk(after)
                self.assertEqual(after.out, "66\n", msg=repr(after))
                # The folder is no sign that the library is used.
                (project / "main.cpp").write_text("int main() {}\n", encoding="utf-8")
                self.assertOk(self.mud("clean", cwd=project, env=env))
                self.assertIn("nothing in the project's build uses it",
                              self.mud("build", cwd=project, env=env).err)

    def test_an_own_module_that_is_asked_twice(self):
        """thrift: libevent's package leaves LIBEVENT_LIBRARIES, which thrift's own module looks for
        and then marks as advanced, with policies of an old CMake."""
        url, _ = self.lib_repo("mv-gull", tag="v0")
        text = (self.tmp / "libs" / "mv-gull" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("mv-gull", {"CMakeLists.txt": text.replace(
            '"set(CMAKE_FIND', '"set(GULL_LIBRARIES Gull::gull)\\nset(GULL_INCLUDE_DIRS '
                               '\\"\\${CMAKE_CURRENT_LIST_DIR}/../../../include\\")\\nset(CMAKE_FIND')})
        self.registry({"gull": {"version": "2.8.2", "git": url, "rev": rev, "find": ["Gull"]}})
        project = self.make_project("twice", {
            "CMakeLists.txt": HEAD.replace("3.20", "3.16") +
                              "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "find_package(Gull QUIET)\nfind_package(Gull REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE ${GULL_LIBRARIES})\n"
                              "target_include_directories(app PRIVATE ${GULL_INCLUDE_DIRS})\n",
            "FindGull.cmake": "find_path(GULL_INCLUDE_DIRS gull_mix.h PATH_SUFFIXES BIRDS2)\n"
                              "find_library(GULL_LIBRARIES NAMES gull)\n"
                              "if(GULL_LIBRARIES AND GULL_INCLUDE_DIRS)\n  set(Gull_FOUND TRUE)\nelse()\n"
                              "  set(Gull_FOUND FALSE)\nendif()\n"
                              "mark_as_advanced(GULL_LIBRARIES GULL_INCLUDE_DIRS)\n",
            "main.cpp": 'extern "C" {\n#include <gull_mix.h>\n}\nint main() { return gull_origin() == 0; }\n'})
        self.assertOk(self.mud("add", "gull", cwd=project))
        self.assertOk(self.mud("run", cwd=project))
        self.assertRunsAgain(project, "")

    @unittest.skipUnless(sys.platform == "darwin", "frameworks")
    def test_a_framework_through_the_flags_of_pkg_config(self):
        """weechat links ${LIBCURL_LDFLAGS}, a list: CMake takes the second word of `-framework
        SystemConfiguration` for a library."""
        url, _ = self.lib_repo("mv-finch", tag="v0")
        text = (self.tmp / "libs" / "mv-finch" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("mv-finch", {"CMakeLists.txt": text.replace(
            "Libs: -L\\${libdir} -lfinch -ltern\n",
            "Libs: -L\\${libdir} -lfinch -ltern\nLibs.private: -framework CoreFoundation\n")})
        self.registry({**self.index, "finch": {"version": "1.0.0", "git": url, "rev": rev}})
        project = self.make_project("flags", {
            "CMakeLists.txt": HEAD + "find_package(PkgConfig REQUIRED)\n"
                              "pkg_check_modules(FINCH REQUIRED finch)\n" + APP +
                              "target_link_libraries(app PRIVATE ${FINCH_LDFLAGS})\n"
                              "target_include_directories(app PRIVATE ${FINCH_INCLUDE_DIRS})\n",
            "main.cpp": "#include <finch.h>\n#include <CoreFoundation/CoreFoundation.h>\n#include <cstdio>\n"
                        "int main() { std::printf(\"%d\\n\", CFAbsoluteTimeGetCurrent() > 0 ? finch_origin() : 0); }\n"})
        self.assertOk(self.mud("add", "finch", cwd=project))
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")

    def test_a_package_that_a_folder_of_the_project_looks_up_for_itself(self):
        """Its targets are not seen from the top-level folder (zeal, coturn)."""
        env = self.gadget()
        config = self.gadgets / "lib" / "cmake" / "Gadget" / "GadgetConfig.cmake"
        config.write_text("add_library(Gadget::gadget INTERFACE IMPORTED)\n"
                          "set_target_properties(Gadget::gadget PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "
                          f'"{self.prefix.as_posix()}/include")\nset(Gadget_FOUND TRUE)\n',
                          encoding="utf-8")
        env["CMAKE_PREFIX_PATH"] = os.pathsep.join([str(self.gadgets), str(self.prefix)])
        main = MAIN.replace("int main", "#ifdef TERN_OF_THE_MACHINE\n#error \"the machine's\"\n#endif\nint main")
        project = self.make_project("inner", {
            "CMakeLists.txt": HEAD + "add_subdirectory(part)\n",
            "part/CMakeLists.txt": "find_package(Gadget REQUIRED)\nfind_library(TERN_LIBRARY tern)\n" + APP +
                                   "target_link_libraries(app PRIVATE Gadget::gadget ${TERN_LIBRARY})\n",
            "part/main.cpp": main})
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")

    def test_headers_that_the_store_has_in_a_folder_of_their_own(self):
        """As FreeType: include/freetype2 in the store, and vcpkg has them beside all others."""
        env = self.machine()
        url, rev = self.lib_repo("mv-gull", tag="v1")
        self.registry({"gull": {"version": "2.8.2", "git": url, "tag": "v1", "rev": rev,
                                "find": ["Gull"]}})
        (self.prefix / "include" / "gull_mix.h").write_text("#error \"the machine's\"\n",
                                                            encoding="utf-8")
        project = self.make_project("apart", {
            "CMakeLists.txt": HEAD + "add_library(Other::other INTERFACE IMPORTED)\n"
                              "set_target_properties(Other::other PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "
                              f'"{self.prefix.as_posix()}/include")\n'
                              "find_package(Gull REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE Other::other Gull::gull)\n",
            "main.cpp": 'extern "C" {\n#include <gull_mix.h>\n}\nint main() { return gull_origin() == 0; }\n'})
        self.assertOk(self.mud("add", "gull", cwd=project, env=env))
        self.assertOk(self.mud("run", cwd=project, env=env))

    def test_a_header_found_in_the_folder_of_another_library(self):
        """dhewm3 finds OpenAL's header in the folder that it was given for curl."""
        env = self.machine()
        shutil.copytree(self.prefix, self.tmp / "both")
        both = self.tmp / "both"
        (both / "include" / "gadget.h").write_text("#define GADGET 1\n", encoding="utf-8")
        library = next(f for f in (both / "lib").iterdir() if "of_the_machine" in f.name)
        gadget = both / "lib" / library.name.replace("tern_of_the_machine", "gadget")
        library.rename(gadget)
        env["CMAKE_PREFIX_PATH"] = str(both)
        project = self.make_project("neighbours", {
            "CMakeLists.txt": HEAD + "find_library(TERN_LIBRARY tern REQUIRED)\n"
                              "find_path(TERN_INCLUDE_DIR tern.h)\nfind_library(GADGET_LIBRARY gadget)\n" +
                              APP + "target_link_libraries(app PRIVATE ${TERN_LIBRARY} ${GADGET_LIBRARY})\n"
                              "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIR})\n",
            "main.cpp": "#include <gadget.h>\n" + MAIN})
        before = self.mud("run", cwd=project, env=env)
        self.assertOk(before)
        self.assertEqual(before.out, "7\n")
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        after = self.mud("run", cwd=project, env=env)
        self.assertOk(after)
        self.assertEqual(after.out, "66\n", msg=repr(after))
        self.assertRunsAgain(project, "66\n", env)

    def test_the_headers_of_what_a_moved_library_needs(self):
        """finch moves alone, and the project takes its tern through it: it is compiled with that
        tern's header, not with the one in the package manager's folder (libheif: libpng, zlib)."""
        env = self.machine()
        url, rev = self.lib_repo("mv-finch", tag="v1")
        self.registry({**self.index, "finch": {"version": "1.0.0", "git": url, "tag": "v1",
                                               "rev": rev}})
        project = self.make_project("through", {
            "CMakeLists.txt": HEAD + "find_package(finch REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE finch::finch)\n"
                              f'target_include_directories(app PRIVATE "{self.prefix.as_posix()}/include")\n',
            "main.cpp": "#include <finch.h>\n#include <tern.h>\n#ifdef TERN_OF_THE_MACHINE\n"
                        "#error \"the machine's\"\n#endif\n#include <cstdio>\n"
                        "int main() { std::printf(\"%d\\n\", tern_origin()); }\n"})
        self.assertOk(self.mud("add", "finch", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n", msg=repr(ran))

    @unittest.skipIf(os.name == "nt", "the variables are those of GCC and Clang")
    def test_a_library_only_the_store_needs(self):
        """finch was built against the store's tern and names it `-ltern`: the project, which moved
        finch alone, links the store's tern with it, and the machine's where it names tern itself."""
        url, rev = self.lib_repo("mv-finch", tag="v1")
        self.registry({**self.index, "finch": {"version": "1.0.0", "git": url, "tag": "v1",
                                               "rev": rev}})
        with_tern = self.machine()
        with_tern["LIBRARY_PATH"] = str(self.prefix / "lib")
        with_tern["CPLUS_INCLUDE_PATH"] = str(self.prefix / "include")
        ways = {
            "target": "find_package(finch REQUIRED)\n" + APP +
                      "target_link_libraries(app PRIVATE finch::finch)\n",
            "named": "find_package(finch REQUIRED)\n" + APP +
                     "target_link_libraries(app PRIVATE finch::named)\n",
            "variables": "find_package(finch REQUIRED)\n" + APP +
                         "target_link_libraries(app PRIVATE ${FINCH_LIBRARIES})\n"
                         "target_include_directories(app PRIVATE ${FINCH_INCLUDE_DIRS})\n",
        }
        if has_pkg_config():
            module = "find_package(PkgConfig REQUIRED)\npkg_check_modules(FINCH REQUIRED {}finch)\n"
            ways["module-target"] = (module.format("IMPORTED_TARGET ") + APP +
                                     "target_link_libraries(app PRIVATE PkgConfig::FINCH)\n")
            ways["module-variables"] = (
                module.format("") + APP +
                "target_link_libraries(app PRIVATE ${FINCH_LIBRARIES})\n"
                "target_include_directories(app PRIVATE ${FINCH_INCLUDE_DIRS})\n")
        main = ("#include <finch.h>\n#include <cstdio>\n"
                "int main() { std::printf(\"%d\\n\", finch_origin()); }\n")
        for name, cmake in ways.items():
            for machine, env in (("with", with_tern), ("without", self.env())):
                with self.subTest(name, machine=machine):
                    own = ("add_executable(own own.cpp)\ntarget_link_libraries(own PRIVATE tern)\n"
                           "add_executable(flag own.cpp)\ntarget_link_libraries(flag PRIVATE -ltern)\n"
                           if machine == "with" else "")
                    project = self.make_project(f"{name}-{machine}", {
                        "CMakeLists.txt": HEAD + cmake + own, "main.cpp": main, "own.cpp": MAIN})
                    self.assertOk(self.mud("add", "finch", cwd=project, env=env))
                    built = self.mud("build", cwd=project, env=env)
                    self.assertOk(built)
                    programs = {"app": "66\n", **({"own": "7\n", "flag": "7\n"} if own else {})}
                    for program, value in programs.items():
                        ran = subprocess.run([project / ".mud" / "build" / "dev" / program],
                                             capture_output=True, text=True)
                        self.assertEqual(ran.stdout, value, msg=f"{program}: {built!r}")
                    again = self.mud("build", cwd=project, env=env)
                    self.assertOk(again)
                    self.assertNotIn("Configuring", again.err, msg=repr(again))
                    self.assertIn("isolated", self.rows(project, env)["finch"])

    def test_what_a_static_library_needs(self):
        """The machine's finch is shared and has its tern inside. The store's is static: a project
        that finds the file by its name, or makes a target of it, links what finch needs too."""
        url, rev = self.lib_repo("mv-finch", tag="v1")
        self.registry({**self.index, "finch": {"version": "1.0.0", "git": url, "tag": "v1",
                                               "rev": rev}})
        find = "find_library(FINCH_LIBRARY finch REQUIRED)\nfind_path(FINCH_INCLUDE_DIR finch.h)\n"
        module = find + (
            "include(FindPackageHandleStandardArgs)\n"
            "find_package_handle_standard_args(Finch DEFAULT_MSG FINCH_LIBRARY)\n"
            "add_library(Own::finch UNKNOWN IMPORTED)\n"
            "set_target_properties(Own::finch PROPERTIES IMPORTED_LOCATION ${FINCH_LIBRARY}\n"
            "  INTERFACE_INCLUDE_DIRECTORIES ${FINCH_INCLUDE_DIR})\n")
        own = "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
        ways = {
            "file": find + APP + "target_link_libraries(app PRIVATE ${FINCH_LIBRARY})\n"
                    "target_include_directories(app PRIVATE ${FINCH_INCLUDE_DIR})\n",
            "through": find + APP + "add_library(part STATIC part.cpp)\n"
                       "target_link_libraries(part PUBLIC debug ${FINCH_LIBRARY}\n"
                       "  optimized ${FINCH_LIBRARY})\n"
                       "target_include_directories(part PUBLIC ${FINCH_INCLUDE_DIR})\n"
                       "target_link_libraries(app PRIVATE part)\n",
            "module": own + "find_package(Finch REQUIRED)\n" + APP +
                      "target_link_libraries(app PRIVATE Own::finch)\n",
            "folder": own + "add_subdirectory(inner)\n",
        }
        main = ("#include <finch.h>\n#include <cstdio>\n"
                "int main() { std::printf(\"%d\\n\", finch_origin()); }\n")
        for name, cmake in ways.items():
            with self.subTest(name):
                project = self.make_project(name, {
                    "CMakeLists.txt": HEAD + cmake, "main.cpp": main, "part.cpp": "int part;\n",
                    "FindFinch.cmake": module, "inner/main.cpp": main,
                    "inner/CMakeLists.txt": "find_package(Finch REQUIRED)\n" + APP +
                                            "target_link_libraries(app PRIVATE Own::finch)\n"})
                self.assertOk(self.mud("add", "finch", cwd=project))
                ran = self.mud("run", cwd=project)
                self.assertOk(ran)
                self.assertEqual(ran.out, "66\n", msg=repr(ran))
                self.assertRunsAgain(project, "66\n")

    def test_a_library_that_names_another_by_its_shared_target(self):
        """libtiff after libjpeg-turbo: its package links libjpeg-turbo::jpeg, which the static
        libjpeg-turbo calls ...::jpeg-static, and looks nothing up."""
        index = {}
        for name in ("stilt", "wader"):
            url, rev = self.lib_repo("mv-" + name, tag="v1")
            index[name] = {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}
        self.registry(index)
        for name, manifest in (("open", 'from-machine = ["*"]\n'), ("isolated", "")):
            with self.subTest(name):
                project = self.make_project(name, {
                    "CMakeLists.txt": HEAD + "find_package(stilt)\nfind_package(wader REQUIRED)\n" +
                                      APP + "target_link_libraries(app PRIVATE wader::wader)\n",
                    "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n[cmake]\n'
                                'root = "CMakeLists.txt"\n' + manifest,
                    "main.cpp": "#include <wader.h>\n#include <cstdio>\n"
                                "int main() { std::printf(\"%d\\n\", wader_origin()); }\n"})
                self.assertOk(self.mud("add", "stilt", "wader", cwd=project))
                ran = self.mud("run", cwd=project)
                self.assertOk(ran)
                self.assertEqual(ran.out, "66\n", msg=repr(ran))
                self.assertRunsAgain(project, "66\n")

    def test_found_and_not_linked(self):
        """A package looked up for what is not a library: a program, a file."""
        for name, main, row in (
                ("tools", "int main() {}\n",
                 "isolated: found, the build uses no header or library of it"),
                ("header", "#include <tern.h>\nint main() {}\n",
                 "isolated: its headers, the build links no library of it")):
            with self.subTest(name):
                project = self.make_project(name, {
                    "CMakeLists.txt": HEAD + "find_package(tern REQUIRED)\n" + APP,
                    "main.cpp": main})
                self.assertOk(self.mud("add", "tern", cwd=project))
                built = self.mud("build", cwd=project)
                self.assertOk(built)
                self.assertEqual(said(built, "warning"), [], msg=repr(built))
                self.assertIn(row, self.rows(project, self.env())["tern"])

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    @unittest.skipUnless(has_pkg_config(), "needs pkg-config")
    def test_pkg_config(self):
        env = self.machine()
        link = APP + "target_link_libraries(app PRIVATE PkgConfig::TERN)\n"
        self.moves(env, "check", "find_package(PkgConfig REQUIRED)\n"
                   "pkg_check_modules(TERN REQUIRED IMPORTED_TARGET libtern>=1.3)\n" + link)
        # A library named without a folder, which the linker looks for itself.
        self.moves(env, "bare", "find_package(PkgConfig REQUIRED)\n"
                   "pkg_check_modules(TERN REQUIRED libtern)\n" + APP +
                   f"target_link_libraries(app PRIVATE -L{self.prefix.as_posix()}/lib"
                   " ${TERN_LIBRARIES})\n"
                   "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIRS})\n")
        self.moves(env, "search", "find_package(PkgConfig REQUIRED)\n"
                   "pkg_search_module(TERN REQUIRED IMPORTED_TARGET no-such-tern tern)\n" + link)

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    @unittest.skipUnless(has_pkg_config(), "needs pkg-config")
    def test_pkg_config_without_a_copy_on_the_machine(self):
        project = self.make_project("bare", {
            "CMakeLists.txt": HEAD + "find_package(PkgConfig REQUIRED)\n"
                              "pkg_check_modules(TERN REQUIRED IMPORTED_TARGET libtern)\n" + APP +
                              "target_link_libraries(app PRIVATE PkgConfig::TERN)\n",
            "main.cpp": MAIN})
        failed = self.mud("build", cwd=project)
        self.assertNotEqual(failed.code, 0)
        self.assertIn("mud add tern", failed.err)
        self.assertOk(self.mud("add", "tern", cwd=project))
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        # The isolated build has the module too.
        manifest = project / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace(
            'from-machine = ["*"]\n', ""), encoding="utf-8")
        ran = self.mud("run", cwd=project)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        self.assertTrue(said(ran, "Finished")[0].endswith(", isolated"), msg=repr(ran))

    def test_a_copy_of_the_project_makes_the_modules_again(self):
        project = self.make_project("first", {
            "CMakeLists.txt": HEAD + "find_package(PkgConfig REQUIRED)\n"
                              "pkg_check_modules(TERN REQUIRED IMPORTED_TARGET libtern)\n" + APP +
                              "target_link_libraries(app PRIVATE PkgConfig::TERN)\n",
            "main.cpp": MAIN})
        self.assertOk(self.mud("add", "tern", cwd=project))
        self.assertOk(self.mud("build", cwd=project))
        self.assertTrue((project / ".mud" / "pc" / "dev" / "libtern.pc").is_file())
        # Its .mud was made for another folder: all of it is mud's, so none is kept aside.
        copy = self.tmp / "copy"
        shutil.copytree(project, copy)
        status = self.mud("status", cwd=copy)
        self.assertOk(status)
        ran = self.mud("run", cwd=copy)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        self.assertIn("Removing what is in .mud/", ran.err)
        self.assertFalse((copy / ".mud.old").exists())
        status = self.mud("status", cwd=copy)
        self.assertIn("mud store 1.3.18", status.out)
        manifest = copy / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace(
            'from-machine = ["*"]\n', ""), encoding="utf-8")
        ran = self.mud("run", cwd=copy)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        self.assertTrue(said(ran, "Finished")[0].endswith(", isolated"), msg=repr(ran))

    @unittest.skipIf(os.name == "nt", "a machine of the tests has none that CMake takes there")
    def test_a_machine_without_pkg_config(self):
        # The modules are all mud's, so that mud's own pkg-config is enough.
        project = self.make_project("none", {
            "CMakeLists.txt": HEAD + "find_package(PkgConfig REQUIRED)\n"
                              "pkg_check_modules(TERN REQUIRED IMPORTED_TARGET libtern)\n" + APP +
                              "target_link_libraries(app PRIVATE PkgConfig::TERN)\n",
            "main.cpp": MAIN})
        programs = self.tmp / "programs"
        programs.mkdir()
        for folder in ("/usr/bin", "/bin"):
            for program in os.listdir(folder):
                if "pkg-config" not in program and "pkgconf" not in program:
                    if not os.path.lexists(programs / program):
                        os.symlink(os.path.join(folder, program), programs / program)
        env = self.env()
        env["PATH"] = str(programs)
        # mud adds the folders of its CMake and Ninja to PATH.
        for variable, names in (("MUD_CMAKE", ("cmake", "ctest")), ("MUD_NINJA", ("ninja",))):
            if variable in env:
                for program in names:
                    (programs / program).unlink(missing_ok=True)
                    os.symlink(os.path.join(os.path.dirname(env[variable]), program),
                               programs / program)
                env[variable] = str(programs / names[0])
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        self.assertIn("PKG_CONFIG_EXECUTABLE:FILEPATH=" + str(self.home),
                      (project / ".mud" / "build" / "dev" / "CMakeCache.txt").read_text())

    def test_the_first_add_keeps_the_lockfile_a_project_brings(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1")
        project = self.make_project("brings", {
            "CMakeLists.txt": HEAD + "include(FetchContent)\n"
                              f"FetchContent_Declare(leaf GIT_REPOSITORY {url} GIT_TAG v1)\n"
                              "FetchContent_MakeAvailable(leaf)\n"
                              "find_package(tern REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE tern::tern)\n",
            "main.cpp": MAIN})
        env = self.machine()
        self.assertOk(self.mud("build", cwd=project, env=env))
        (project / ".mud" / "mud.lock").rename(project / "mud.lock")
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "66\n")
        text = (project / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('name = "tern"', text)
        self.assertIn("declared = true", text)
        self.assertFalse((project / ".mud" / "mud.lock").exists())

    def test_vcpkg(self):
        """vcpkg's toolchain file replaces find_package by a macro, which searches vcpkg's own
        folders into the module's variables and stops when it finds nothing there."""
        env = self.machine()
        tools = self.make_project("tools", {
            "vcpkg.cmake":
                "include_guard(GLOBAL)\n"
                "macro(find_package name)\n"
                "  if(\"${name}\" STREQUAL \"Tern\")\n"
                "    set(ARGS ${name} ${ARGN})\n"
                "    include(${WRAPPERS}/vcpkg-cmake-wrapper.cmake)\n"
                "  else()\n    _find_package(${name} ${ARGN})\n  endif()\nendmacro()\n",
            "vcpkg-cmake-wrapper.cmake":
                f"find_path(TERN_INCLUDE_DIR tern.h PATHS {self.prefix.as_posix()}/include"
                " NO_DEFAULT_PATH)\n"
                f"find_library(TERN_LIBRARY tern PATHS {self.prefix.as_posix()}/lib"
                " NO_DEFAULT_PATH)\n"
                "if(NOT TERN_INCLUDE_DIR OR NOT TERN_LIBRARY)\n"
                "  message(FATAL_ERROR \"broken installation\")\nendif()\n"
                "_find_package(${ARGS})\n"})
        toolchain = tools / "vcpkg.cmake"
        text = toolchain.read_text(encoding="utf-8")
        toolchain.write_text(f"set(WRAPPERS {tools.as_posix()})\n{text}", encoding="utf-8")
        env["CMAKE_TOOLCHAIN_FILE"] = str(toolchain)
        self.moves(env, "vcpkg",
                   "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                   "find_package(Tern MODULE REQUIRED)\n" + APP +
                   "target_link_libraries(app PRIVATE ${TERN_LIBRARIES})\n"
                   "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIRS})\n",
                   {"FindTern.cmake": FIND_MODULE.format(name="TERN", find="Tern")})

    def test_vcpkg_and_a_module_with_names_of_its_own(self):
        """vcpkg looks OpenSSL up into the variables of CMake's FindOpenSSL, which are not all named
        after the package: LIB_EAY_DEBUG with Visual C++, OPENSSL_SSL_LIBRARY elsewhere (coturn)."""
        url, rev = self.lib_repo("mv-seal", tag="v1")
        self.registry({"seal": {"version": "4.1.0", "git": url, "tag": "v1", "rev": rev,
                                "find": ["OpenSSL"], "targets": ["OpenSSL::SSL"]}})
        machine = self.make_project("seal", {})
        shutil.copytree(self.tmp / "libs" / "mv-seal", machine, dirs_exist_ok=True)
        (machine / "ssl.c").write_text("int seal_origin(void) { return 7; }\n", encoding="utf-8")
        env = self.env()
        prefix = (self.tmp / "vcpkg").as_posix()
        cmake = env.get("MUD_CMAKE", "cmake")
        for command in (["-S", machine, "-B", machine / "b", "-G", "Ninja",
                         f"-DCMAKE_INSTALL_PREFIX={prefix}", "-DCMAKE_BUILD_TYPE=Debug"],
                        ["--build", machine / "b"], ["--install", machine / "b"]):
            subprocess.run([cmake, *map(str, command)], env=env, check=True, capture_output=True)
        names = ("LIB_EAY_DEBUG LIB_EAY_RELEASE SSL_EAY_DEBUG SSL_EAY_RELEASE" if os.name == "nt"
                 else "OPENSSL_CRYPTO_LIBRARY OPENSSL_SSL_LIBRARY")
        tools = self.make_project("tools", {
            "vcpkg.cmake":
                "include_guard(GLOBAL)\nmacro(find_package name)\n"
                f"  foreach(variable {names})\n"
                "    set(which crypto)\n"
                "    if(variable MATCHES \"SSL_EAY|SSL_LIBRARY\")\n      set(which ssl)\n    endif()\n"
                f"    find_library(${{variable}} NAMES lib${{which}} ${{which}} PATHS \"{prefix}/lib\""
                " NO_DEFAULT_PATH)\n  endforeach()\n"
                f"  find_path(OPENSSL_INCLUDE_DIR openssl/ssl.h PATHS \"{prefix}/include\""
                " NO_DEFAULT_PATH)\n"
                f"  set(OPENSSL_ROOT_DIR \"{prefix}\")\n"
                "  _find_package(${name} ${ARGN})\n  unset(OPENSSL_ROOT_DIR)\nendmacro()\n"})
        ways = {"toolchain": ("CMAKE_TOOLCHAIN_FILE", str(tools / "vcpkg.cmake"), ""),
                # As Homebrew's openssl@3 is named, by the user or by the project.
                "environment": ("OPENSSL_ROOT_DIR", prefix, ""),
                "project": ("OTHER", "", f'set(OPENSSL_ROOT_DIR "{prefix}")\n')}
        for way, (variable, value, line) in ways.items():
            with self.subTest(way):
                self.moves_seal(way, {**env, variable: value}, line)

    def test_what_a_static_library_asks_its_users_to_define(self):
        """libarchive's header takes its functions from a DLL without LIBARCHIVE_STATIC, which its
        .pc file says and CMake's Find module does not (zeal)."""
        url, rev = self.lib_repo("mv-seal", tag="v1")
        self.registry({"seal": {"version": "4.1.0", "git": url, "tag": "v1", "rev": rev,
                                "find": ["OpenSSL"], "targets": ["OpenSSL::SSL"]}})
        ways = {"target": "find_package(OpenSSL REQUIRED)\n" + APP +
                          "target_link_libraries(app PRIVATE OpenSSL::SSL)\n",
                "file": "find_library(SEAL NAMES libssl ssl REQUIRED)\nfind_library(CRYPTO NAMES libcrypto "
                        "crypto)\nfind_path(SEAL_INCLUDE openssl/ssl.h)\n" + APP +
                        "target_link_libraries(app PRIVATE ${SEAL} ${CRYPTO})\n"
                        "target_include_directories(app PRIVATE ${SEAL_INCLUDE})\n"}
        for way, cmake in ways.items():
            with self.subTest(way):
                project = self.make_project(way, {
                    "CMakeLists.txt": HEAD + cmake,
                    "main.cpp": "#ifndef SEAL_STATIC\n#error \"the DLL's\"\n#endif\n"
                                "#include <openssl/ssl.h>\nint main() { return seal_origin() != 66; }\n"})
                self.assertOk(self.mud("add", "seal", cwd=project))
                self.assertOk(self.mud("run", cwd=project))

    def test_what_a_library_needs_that_cmakes_own_module_finds(self):
        """CMake's FindLibArchive names no library that a static libarchive needs (zeal)."""
        self.lib_repo("mv-seal", tag="v0")
        text = (self.tmp / "libs" / "mv-seal" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("mv-seal", {
            "CMakeLists.txt": text + "find_package(tern REQUIRED)\n"
                              "target_link_libraries(ssl PRIVATE tern::tern)\n",
            "ssl.c": "#include <tern.h>\nint seal_origin(void) { return tern_origin(); }\n"})
        url = "file://" + (self.tmp / "libs" / "mv-seal").as_posix()
        self.registry({**self.index, "seal": {"version": "4.1.0", "git": url, "rev": rev, "deps": ["tern"],
                                              "find": ["OpenSSL"], "targets": ["OpenSSL::SSL"]}})
        ways = {"target": "find_package(OpenSSL REQUIRED)\n" + APP +
                          "target_link_libraries(app PRIVATE OpenSSL::SSL)\n",
                "file": "find_library(SEAL NAMES libssl ssl REQUIRED)\n"
                        "find_path(SEAL_INCLUDE openssl/ssl.h)\n" + APP +
                        "target_link_libraries(app PRIVATE ${SEAL})\n"
                        "target_include_directories(app PRIVATE ${SEAL_INCLUDE})\n"}
        for way, cmake in ways.items():
            with self.subTest(way):
                project = self.make_project(way, {
                    "CMakeLists.txt": HEAD + cmake,
                    "main.cpp": "#include <openssl/ssl.h>\nint main() { return seal_origin() != 66; }\n"})
                self.assertOk(self.mud("add", "seal", cwd=project))
                self.assertOk(self.mud("run", cwd=project))

    def moves_seal(self, way, env, line):
        project = self.make_project(way, {
            "CMakeLists.txt": HEAD + line + "find_package(OpenSSL REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE OpenSSL::SSL)\n",
            "main.cpp": "#include <openssl/ssl.h>\n#include <cstdio>\n"
                        "int main() { std::printf(\"%d\\n\", seal_origin()); }\n"})
        before = self.mud("run", cwd=project, env=env)
        self.assertOk(before)
        self.assertEqual(before.out, "7\n")
        self.assertOk(self.mud("add", "seal", cwd=project, env=env))
        after = self.mud("run", cwd=project, env=env)
        self.assertOk(after)
        self.assertEqual(after.out, "66\n", msg=repr(after))
        self.assertRunsAgain(project, "66\n", env)

    def test_a_copy_the_project_brings_along_stays(self):
        """The project points a Find module at a library it builds itself, for another one that it
        brings along too: that is neither the machine's nor for the store to replace."""
        project = self.make_project("brings", {
            "CMakeLists.txt": HEAD + "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR})\n"
                              "file(COPY tern.h DESTINATION ${CMAKE_BINARY_DIR}/made)\n"
                              "add_library(own_tern STATIC tern.c)\n"
                              "set(TERN_LIBRARY own_tern)\n"
                              "set(TERN_INCLUDE_DIR ${CMAKE_BINARY_DIR}/made)\n"
                              "find_package(Tern MODULE REQUIRED)\n" + APP +
                              "target_link_libraries(app PRIVATE ${TERN_LIBRARIES})\n"
                              "target_include_directories(app PRIVATE ${TERN_INCLUDE_DIRS})\n",
            "FindTern.cmake": FIND_MODULE.format(name="TERN", find="Tern"),
            "tern.h": (self.tmp / "libs" / "mv-tern" / "tern.h").read_text(encoding="utf-8"),
            "tern.c": "int tern_origin(void) { return 5; }\n",
            "main.cpp": MAIN})
        env = self.env()
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "5\n")
        self.assertIn("Using no library from this machine", ran.err, msg=repr(ran))
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "5\n")
        self.assertIn("warning: `tern` is in mud.toml, but nothing in the project's build uses it",
                      ran.err)
        self.assertRunsAgain(project, "5\n", env)

    def test_a_lookup_that_still_reaches_the_machine_is_reported(self):
        env = self.machine()
        folder = self.prefix.as_posix()
        project = self.make_project("pinned", {
            "CMakeLists.txt": HEAD +
                              f"find_library(TERN_LIBRARY tern PATHS {folder}/lib NO_DEFAULT_PATH)\n"
                              f"include_directories({folder}/include)\n" + APP +
                              "target_link_libraries(app PRIVATE ${TERN_LIBRARY})\n",
            "main.cpp": MAIN})
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "7\n", msg=repr(ran))
        way = "its own find of `TERN_LIBRARY`" if self.cmake_version() >= (4, 1) else \
            "the linked library"
        self.assertIn("warning: `tern` is in mud.toml, but the project still takes it from this "
                      f"machine through {way}", ran.err, msg=repr(ran))
        self.assertIn("Using 1 package from this machine", ran.err, msg=repr(ran))
        row = self.rows(project, env)["tern"]
        self.assertIn("not isolated", row)
        self.assertIn(way, row)
        self.assertNotIn("mud store", row)

        # The same with the path written out: only the link tells.
        library = next(p for p in (self.prefix / "lib").iterdir()
                       if p.name in ("libtern.a", "tern.lib")).as_posix()
        project = self.make_project("written", {
            "CMakeLists.txt": HEAD + f"include_directories({folder}/include)\n" + APP +
                              f"target_link_libraries(app PRIVATE {library})\n",
            "main.cpp": MAIN})
        self.assertOk(self.mud("add", "tern", cwd=project, env=env))
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertIn("still takes it from this machine through the linked library", ran.err,
                      msg=repr(ran))

    def test_a_dependency_nothing_uses_is_reported(self):
        project = self.make_project("unused", {
            "CMakeLists.txt": HEAD + APP, "main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("add", "tern", cwd=project))
        ran = self.mud("build", cwd=project)
        self.assertOk(ran)
        self.assertIn("warning: `tern` is in mud.toml, but nothing in the project's build uses it",
                      ran.err, msg=repr(ran))
        self.assertIn("nothing in the project's build uses it", self.rows(project, None)["tern"])

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    @unittest.skipUnless(has_pkg_config(), "needs pkg-config")
    def test_a_package_looked_up_in_several_ways_is_one_row(self):
        env = self.machine()
        project = self.make_project("twice", {
            "CMakeLists.txt": HEAD + "find_package(tern CONFIG REQUIRED)\n"
                              "find_package(PkgConfig REQUIRED)\n"
                              "pkg_check_modules(LIBTERN REQUIRED libtern)\n"
                              "find_library(TERN_LIBRARY tern)\n"
                              "find_path(TERN_INCLUDE_DIR tern.h)\n" + APP +
                              "target_link_libraries(app PRIVATE tern::tern)\n",
            "main.cpp": MAIN})
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertIn("Using 1 package from this machine", ran.err, msg=repr(ran))
        rows = self.rows(project, env)
        self.assertEqual(set(rows), {"tern"}, msg=rows)
        self.assertIn("this machine: ", rows["tern"])

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    @unittest.skipUnless(has_pkg_config(), "needs pkg-config")
    def test_the_hint_of_a_find_module_of_cmake_is_not_the_projects(self):
        # CMake's FindSQLite3 asks pkg-config for sqlite3, and then looks where the store is.
        source = self.make_project("libs/sqlite", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(sqlite C)\n"
                              "add_library(sqlite3 STATIC s.c)\ninstall(TARGETS sqlite3 EXPORT s)\n"
                              "install(FILES sqlite3.h DESTINATION include)\n"
                              "install(EXPORT s FILE sqlite3-config.cmake NAMESPACE SQLite:: DESTINATION lib/cmake/sqlite3)\n",
            "s.c": "int sqlite3_origin(void) { return 3; }\n",
            "sqlite3.h": '#define SQLITE_VERSION "3.50.0"\n#ifdef __cplusplus\nextern "C"\n#endif\nint sqlite3_origin(void);\n'})
        self._git(source, "init", "--quiet")
        self._git(source, "add", "--all")
        self._git(source, "commit", "--quiet", "--message", "sqlite")
        self.registry({**self.index, "sqlite3": {
            "version": "3.50.0", "git": source.as_uri(), "rev": self._git(source, "rev-parse", "HEAD"),
            "find": ["SQLite3"], "module-only": ["SQLite3"]}})
        env = self.machine()
        (self.prefix / "lib" / "pkgconfig" / "sqlite3.pc").write_text(
            PC.format(prefix=self.prefix.as_posix(), name="sqlite3", version="3.40.0", library="sqlite3"), encoding="utf-8")
        project = self.make_project("base", {
            "CMakeLists.txt": HEAD + "find_package(SQLite3 REQUIRED)\n" + APP + "target_link_libraries(app PRIVATE SQLite::SQLite3)\n",
            "main.cpp": "#include <sqlite3.h>\nint main() { return sqlite3_origin() - 3; }\n"})
        self.assertOk(self.mud("add", "sqlite3", cwd=project, env=env))
        built = self.mud("run", cwd=project, env=env)
        self.assertOk(built)
        cache = (project / ".mud" / "build" / "dev" / "CMakeCache.txt").read_text(encoding="utf-8")
        self.assertIn("PC_SQLite3_MODULE_NAME:INTERNAL=sqlite3", cache)
        self.assertNotIn("warning:", built.err, msg=repr(built))
        self.assertIn("Using no library from this machine", built.err, msg=repr(built))

    @unittest.skipIf(os.name == "nt", "the pkg-config lookups of these tests are not run on Windows")
    @unittest.skipUnless(has_pkg_config(), "needs pkg-config")
    def test_what_a_librarys_own_package_looks_up_is_the_librarys(self):
        # As fluidsynth's config file, whose find modules ask pkg-config for dbus-1.
        source = self.tmp / "libs" / "synth"
        files = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(synth C)\n"
                              "add_library(synth STATIC synth.c)\n"
                              "install(TARGETS synth EXPORT synth-targets)\n"
                              "install(EXPORT synth-targets NAMESPACE synth:: DESTINATION lib/cmake/synth)\n"
                              "install(FILES synth-config.cmake FindBus.cmake DESTINATION lib/cmake/synth)\n",
            "synth.c": "int synth(void) { return 1; }\n",
            "synth-config.cmake": "list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_LIST_DIR})\n"
                                  "find_package(Bus QUIET)\n"
                                  "include(${CMAKE_CURRENT_LIST_DIR}/synth-targets.cmake)\n",
            "FindBus.cmake": "find_package(PkgConfig QUIET)\npkg_check_modules(PC_BUS QUIET libtern)\n"
                             "set(Bus_FOUND TRUE)\n",
        }
        for name, text in files.items():
            (source / name).parent.mkdir(parents=True, exist_ok=True)
            (source / name).write_text(text, encoding="utf-8")
        self._git(source, "init", "--quiet")
        self._git(source, "add", "--all")
        self._git(source, "commit", "--quiet", "--message", "synth")
        self.registry({**self.index, "synth": {"version": "1.0.0", "git": source.as_uri(),
                                               "rev": self._git(source, "rev-parse", "HEAD")}})
        env = self.machine()
        cmake = (HEAD + "find_package(synth CONFIG REQUIRED)\n" + APP +
                 "target_link_libraries(app PRIVATE synth::synth)\n")
        project = self.make_project("plays", {
            "CMakeLists.txt": cmake, "main.cpp": 'extern "C" int synth(void);\nint main() { return synth() - 1; }\n'})
        self.assertOk(self.mud("add", "synth", cwd=project, env=env))
        for again in (False, True):
            with self.subTest(again=again):
                if again:  # the cache of the last configure has the module already
                    (project / "CMakeLists.txt").write_text(cmake + "# changed\n", encoding="utf-8")
                built = self.mud("build", cwd=project, env=env)
                self.assertOk(built)
                cache = (project / ".mud" / "build" / "dev" / "CMakeCache.txt").read_text(encoding="utf-8")
                self.assertIn("PC_BUS_MODULE_NAME:INTERNAL=libtern", cache)
                self.assertIn("Using no library from this machine", built.err, msg=repr(built))
                self.assertEqual(set(self.rows(project, env)), {"synth"})
        # The same module, asked for by the project as well, is the project's.
        (project / "CMakeLists.txt").write_text(
            cmake + "find_package(PkgConfig REQUIRED)\npkg_check_modules(MINE REQUIRED libtern)\n",
            encoding="utf-8")
        built = self.mud("build", cwd=project, env=env)
        self.assertOk(built)
        self.assertIn("Using 1 package from this machine", built.err, msg=repr(built))
        self.assertEqual(set(self.rows(project, env)), {"synth", "libtern"})
