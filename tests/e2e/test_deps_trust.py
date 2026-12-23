"""What the per-user folder may be and who may use it: its sources, which every build shares and
none changes, and its entries (store.md), the compiler in the build key (toolchain.md, "Build
profile"), root, other users, and where the folder lies."""

import os
import re
import shutil
import sys
import unittest
from pathlib import Path

from mudtest import AS_ROOT, MudTestCase


def manifest(rest):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n{rest}'


SRCMUT_CMAKE = """cmake_minimum_required(VERSION 3.20)
project(srcmut C)
option(SRCMUT_FAST "fast" OFF)
if(SRCMUT_FAST)
  set(SRCMUT_VALUE 1)
else()
  set(SRCMUT_VALUE 0)
endif()
# Generated into the source tree once, as some libraries do.
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/include/srcmut_config.h")
  file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/include/srcmut_config.h" "#define SRCMUT_VALUE ${SRCMUT_VALUE}\\n")
endif()
add_library(srcmut STATIC srcmut.c)
target_include_directories(srcmut PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)
install(TARGETS srcmut EXPORT srcmutTargets ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
install(EXPORT srcmutTargets NAMESPACE srcmut:: DESTINATION lib/cmake/srcmut)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/srcmutConfig.cmake" "include(\\"\\${CMAKE_CURRENT_LIST_DIR}/srcmutTargets.cmake\\")\\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/srcmutConfig.cmake" DESTINATION lib/cmake/srcmut)
"""

SRCMUT_MAIN = (
    "#include <cstdio>\n"
    'extern "C" {\n#include "srcmut.h"\n}\n'
    'int main() { std::printf("%d\\n", srcmut_value()); }\n'
)


def git_repo(test, folder, files):
    """A git repository at <tmp>/<folder> holding `files`, with one commit. Returns its file://
    URL and the commit."""
    repo = test.make_project(folder, files)
    test._git(repo, "init", "--quiet")
    test._git(repo, "config", "uploadpack.allowAnySHA1InWant", "true")
    test._git(repo, "add", "--all")
    test._git(repo, "commit", "--quiet", "--message", "init")
    return repo.as_uri(), test._git(repo, "rev-parse", "HEAD")


# Root may write into a read-only folder, so as root every build starts in a copy, unannounced.
class SharedSourcesTest(MudTestCase):
    """store.md, "Sources": a source folder is shared by every build of it and no build changes
    it; a build that writes into its source works in a copy."""

    @unittest.skipIf(sys.platform == "win32", "Windows creates files in a read-only folder")
    def test_a_build_that_writes_into_its_source_does_not_change_other_builds(self):
        url, rev = git_repo(
            self,
            "libs/srcmut",
            {
                "CMakeLists.txt": SRCMUT_CMAKE,
                "include/srcmut.h": '#include "srcmut_config.h"\nint srcmut_value(void);\n',
                "srcmut.c": '#include "srcmut.h"\nint srcmut_value(void) { return SRCMUT_VALUE; }\n',
            },
        )
        results = {}
        for name, fast in (("pa", "true"), ("pb", "false")):
            dep = f'srcmut = {{ git = "{url}", rev = "{rev}", options = {{ SRCMUT_FAST = {fast} }} }}'
            proj = self.make_project(
                name, {"mud.toml": manifest(f"\n[dependencies]\n{dep}\n"), "src/main.cpp": SRCMUT_MAIN}
            )
            results[name] = self.mud("run", cwd=proj)
            self.assertOk(results[name])
        self.assertEqual(results["pa"].out, "1\n", msg=repr(results["pa"]))
        self.assertEqual(results["pb"].out, "0\n", msg=repr(results["pb"]))
        if not AS_ROOT:
            self.assertIn("Copying", results["pa"].err, msg=repr(results["pa"]))
        [source] = list((self.home / "src").glob("srcmut-*[0-9a-f]"))
        self.assertFalse((source / "include" / "srcmut_config.h").exists())
        for path in (source / "include", source / "srcmut.c"):
            self.assertFalse(os.stat(path).st_mode & 0o222, msg=str(path))
        self.assertEqual(list((self.home / "build").glob("srcmut-*")), [])

    # store.md, "Limits": on Windows the read-only attribute protects a source's files, not its
    # folders, so a new file written there is not refused.
    @unittest.skipIf(sys.platform == "win32", "Windows does not refuse a new file in a source folder")
    def test_an_in_source_commands_recipe_builds_in_a_copy(self):
        url, rev = self.lib_repo("be-commands")
        in_source = {
            "tools": ["sh", "make"],
            "configure": [["sh", "-ec", 'cd "{source}" && sh ./configure --prefix="{prefix}"']],
            "build": [["make", "-C", "{source}", "CFLAGS={cflags}"]],
            "install": [["make", "-C", "{source}", "install"]],
        }
        self.registry(
            {"be-commands": {"version": "1.0.0", "git": url, "rev": rev, "build": "commands",
                             "commands": in_source}}
        )
        proj = self.make_project(
            "app",
            {
                "mud.toml": manifest('\n[dependencies]\nbe-commands = "1"\n'),
                "src/main.cpp": '#include <iostream>\n#include "becommands.h"\n'
                "int main() { std::cout << be_commands_value() << '\\n'; }\n",
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        [source] = list((self.home / "src").glob("be-commands-*[0-9a-f]"))
        self.assertFalse((source / "config.mk").exists())
        self.assertEqual(Path(str(source) + ".writes").exists(), not AS_ROOT)

    def assert_built_in_a_copy(self, home, folder, res, written):
        """What a build that wrote into its source and built in a copy leaves: the shared source
        as it was unpacked and read-only, the marker beside it, and no build folder."""
        if not AS_ROOT:
            self.assertIn("Copying", res.err, msg=repr(res))
        [source] = list((home / "src").glob(folder + "-*[0-9a-f]"))
        self.assertFalse((source / written).exists())
        for path in source.rglob("*"):
            self.assertFalse(os.lstat(path).st_mode & 0o222, msg=str(path))
        self.assertEqual(Path(str(source) + ".writes").exists(), not AS_ROOT)
        self.assertEqual(list((home / "build").glob(folder + "-*")), [], msg=repr(res))

    @unittest.skipIf(sys.platform == "win32", "Windows creates files in a read-only folder")
    def test_a_cmake_build_that_writes_into_its_source_at_any_step_builds_in_a_copy(self):
        """The refused attempt has copied read-only folders of its source into its build folder
        (file(COPY) keeps permissions); they are removed before the build starts again."""
        url, rev = self.lib_repo("src-writes")
        for when in ("configure", "build", "install"):
            with self.subTest(when=when):
                # A home of its own: the marker of one build would spare the next the refusal.
                home = self.tmp / f"home-{when}"
                env = self.env()
                env["MUD_HOME"] = str(home)
                dep = (f'srcwrites = {{ git = "{url}", rev = "{rev}", '
                       f'options = {{ SRCWRITES_WHEN = "{when}" }} }}')
                proj = self.make_project(
                    f"app-{when}",
                    {
                        "mud.toml": manifest(f"\n[dependencies]\n{dep}\n"),
                        "src/main.cpp": '#include <cstdio>\nextern "C" {\n#include "srcwrites.h"\n}\n'
                        'int main() { std::printf("%d\\n", srcwrites_value()); }\n',
                    },
                )
                res = self.mud("run", cwd=proj, env=env)
                self.assertOk(res)
                self.assertEqual(res.out, "7\n", msg=repr(res))
                self.assert_built_in_a_copy(home, "srcwrites", res, "data/written.txt")

    @unittest.skipIf(sys.platform == "win32", "Windows creates files in a read-only folder")
    @unittest.skipIf(AS_ROOT, "root writes into a read-only folder")
    def test_a_build_copied_at_configure_that_fails_later_is_not_built_again(self):
        """The copy made for a configure that wrote into its source is that build's: when the
        build then fails for another reason (a leak), it is not started a second time."""
        from test_intercept_isolation_and_leaks import InterceptIsolationAndLeaks

        decoy = InterceptIsolationAndLeaks._install_decoy(self)
        url, rev = self.lib_repo("src-writes")
        dep = (f'srcwrites = {{ git = "{url}", rev = "{rev}", options = {{ '
               f'SRCWRITES_WHEN = "configure", SRCWRITES_LEAK_DIR = "{decoy.as_posix()}" }} }}')
        proj = self.make_project(
            "app-leak", {"mud.toml": manifest(f"\n[dependencies]\n{dep}\n"),
                         "src/main.cpp": "int main() { return 0; }\n"}
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        err, _ = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`srcwrites` picked up", err, msg=repr(res))
        self.assertEqual(res.err.count("Copying"), 1, msg=repr(res))
        building = [line for line in res.err.splitlines()
                    if line.strip().startswith("Building srcwrites")]
        self.assertEqual(len(building), 1, msg=repr(res))

    @unittest.skipIf(sys.platform == "win32", "`commands` recipes are refused on Windows")
    def test_a_commands_recipe_that_builds_in_a_copy_of_its_source_tree_builds_in_a_copy(self):
        """A recipe that copies its source into its build folder and builds there, as LuaJIT's
        does: the copied folders are read-only, so the first attempt is refused and leaves them
        behind, and they are removed before the build starts again."""
        url, rev = self.lib_repo("src-writes-commands")
        recipe = {
            "tools": ["sh", "make"],
            "configure": [["sh", "-ec", 'cp -R "{source}/." . && sh ./configure --prefix="{prefix}"']],
            "build": [["make", "CFLAGS={cflags}"]],
            "install": [["make", "install"]],
        }
        self.registry(
            {"src-writes-commands": {"version": "1.0.0", "git": url, "rev": rev,
                                     "build": "commands", "commands": recipe}}
        )
        proj = self.make_project(
            "app",
            {
                "mud.toml": manifest('\n[dependencies]\nsrc-writes-commands = "1"\n'),
                "src/main.cpp": '#include <cstdio>\n#include "srcwritescmd.h"\n'
                'int main() { std::printf("%d\\n", srcwritescmd_value()); }\n',
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "9\n", msg=repr(res))
        self.assert_built_in_a_copy(self.home, "src-writes-commands", res, "lib/srcwritescmd.o")


LEAF_MAIN = (
    "#include <cstdio>\n"
    '#include "basic_leaf.hpp"\n'
    'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n'
)


def building(completed, name):
    prefix = f"{'Building':>12} {name}"
    return any(line == prefix or line.startswith(prefix + " ") for line in completed.err.splitlines())


class CompilerIdentityTest(MudTestCase):
    """toolchain.md, "Build profile": two compilers that report the same id and version do not
    share store entries or a toolchain file."""

    @unittest.skipIf(sys.platform == "win32", "a shell script cannot be the compiler on Windows")
    def test_a_wrapper_script_gets_its_own_entries_and_toolchain_file(self):
        url, rev = self.lib_repo("basic-leaf")
        proj = self.make_project(
            "app",
            {
                "mud.toml": manifest(f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", rev = "{rev}" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        first = self.mud("build", cwd=proj)
        self.assertOk(first)
        self.assertTrue(building(first, "basic-leaf"), msg=repr(first))

        # A wrapper that passes everything on, as ccache or a sanitizer wrapper would: it reports
        # the same compiler id, version and macros.
        wrap = self.tmp / "wrap"
        wrap.mkdir()
        for name, real in (("cc", "cc"), ("c++", "c++")):
            script = wrap / name
            script.write_text(f'#!/bin/sh\nexec "{shutil.which(real)}" "$@"\n', encoding="utf-8")
            script.chmod(0o755)
        # CMake looks for the archiver only beside the compiler.
        for tool in ("ar", "ranlib"):
            (wrap / tool).symlink_to(shutil.which(tool))
        env = self.env()
        env["CC"] = str(wrap / "cc")
        env["CXX"] = str(wrap / "c++")
        shutil.rmtree(proj / ".mud")
        second = self.mud("build", cwd=proj, env=env)
        self.assertOk(second)
        self.assertTrue(building(second, "basic-leaf"), msg=repr(second))
        self.assertEqual(len(self.entries("basic-leaf")), 2)

        texts = [path.read_text(encoding="utf-8") for path in (self.home / "toolchain").glob("*.cmake")]
        self.assertEqual(len(texts), 2, msg=texts)
        self.assertEqual(sum(str(wrap / "c++") in text for text in texts), 1, msg=texts)

        # The first compiler again: its entry and its toolchain file are as they were.
        shutil.rmtree(proj / ".mud")
        third = self.mud("build", cwd=proj)
        self.assertOk(third)
        self.assertFalse(building(third, "basic-leaf"), msg=repr(third))


@unittest.skipUnless(AS_ROOT, "only root can write everywhere, and give a file to somebody else")
class RootTest(MudTestCase):
    """What only shows as root, whom no permission stops."""

    def app(self, name, cmake, rest=""):
        return self.make_project(name, {
            "mud.toml": manifest('\n[cmake]\nroot = "CMakeLists.txt"\n' + rest),
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(app C)\n"
                              "include(FetchContent)\n" + cmake +
                              "add_executable(app main.c)\n",
            "main.c": "int main(void) { return 0; }\n",
        })

    def assert_shared_sources_unchanged(self, name):
        [source] = list((self.home / "src").glob(name + "-*[0-9a-f]"))
        self.assertFalse((source / "written.h").exists())

    def test_a_source_given_to_the_project_is_its_own_copy(self):
        self.registry({})
        url, rev = git_repo(self, "libs/plain", {"data.h": "#define DATA 1\n"})
        cmake = (
            f"FetchContent_Declare(plain GIT_REPOSITORY {url} GIT_TAG {rev})\n"
            "FetchContent_MakeAvailable(plain)\n"
            'if(EXISTS "${plain_SOURCE_DIR}/written.h" AND NOT EXISTS "${CMAKE_BINARY_DIR}/mine")\n'
            '  message(FATAL_ERROR "another project wrote into the source")\n'
            "endif()\n"
            'file(WRITE "${plain_SOURCE_DIR}/written.h" "x")\n'
            'file(WRITE "${CMAKE_BINARY_DIR}/mine" "x")\n'
        )
        for name in ("one", "two"):
            proj = self.app(name, cmake)
            self.assertOk(self.mud("build", cwd=proj))
            self.assert_shared_sources_unchanged("plain")
            self.assertEqual(len(list((proj / ".mud" / "src").glob("dev/plain-*/written.h"))), 1)
            self.assertOk(self.mud("build", "--release", cwd=proj))

    def test_a_vendored_source_given_to_a_library_is_a_copy(self):
        inner_url, inner_rev = git_repo(self, "libs/inner", {"data.h": "#define DATA 1\n"})
        url, rev = git_repo(self, "libs/outer", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\nproject(outer C)\n"
                              "include(FetchContent)\n"
                              f"FetchContent_Declare(inner GIT_REPOSITORY {inner_url} GIT_TAG {inner_rev})\n"
                              "FetchContent_MakeAvailable(inner)\n"
                              'file(WRITE "${inner_SOURCE_DIR}/written.h" "/* */")\n'
                              "add_library(outer STATIC outer.c)\n"
                              'target_include_directories(outer PRIVATE "${inner_SOURCE_DIR}")\n'
                              "install(TARGETS outer EXPORT outerTargets ARCHIVE DESTINATION lib)\n"
                              "install(EXPORT outerTargets NAMESPACE outer:: FILE outerConfig.cmake "
                              "DESTINATION lib/cmake/outer)\n",
            "outer.c": '#include "written.h"\n#include "data.h"\nint outer(void) { return DATA; }\n',
        })
        self.registry({"outer": {"version": "1.0.0", "git": url, "rev": rev, "find": ["outer"],
                                 "vendor": {"inner": {"git": inner_url, "rev": inner_rev}}}})
        proj = self.app("app", "", '\n[dependencies]\nouter = "1"\n')
        self.assertOk(self.mud("build", cwd=proj))
        self.assert_shared_sources_unchanged("inner")
        self.assertEqual(list((self.home / "build").glob("outer-*")), [])
