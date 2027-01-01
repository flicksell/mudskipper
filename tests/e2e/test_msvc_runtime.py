"""End-to-end tests: the MSVC runtime library a project links, which its dependencies are built
for (docs/contracts/toolchain.md, "MSVC runtime library")."""

import json
import sys
import unittest

from mudtest import FIXTURES, MudTestCase

WINDOWS = sys.platform == "win32"

# Calls a function of the C runtime: built with the DLL runtime (/MD, /MDd) the object refers
# to it as __imp__stricmp, which the static runtime (/MT) does not define, and the link fails.
ALPHA_C = """#include "alpha/alpha.h"
#ifdef _WIN32
#include <string.h>
#define alpha_casecmp _stricmp
#else
#include <strings.h>
#define alpha_casecmp strcasecmp
#endif
int alpha_value(void) { return alpha_casecmp("Alpha", "ALPHA") == 0 ? 11 : 0; }
"""

MAIN_C = '#include <stdio.h>\n#include "alpha/alpha.h"\nint main(void) { printf("%d\\n", alpha_value()); return 0; }\n'


# As abseil's CMakeLists.txt: the DLL runtime, unless an option of the library's own is on.
OWN_CHOICE = """option(ALPHA_MSVC_STATIC_RUNTIME "Link static runtime libraries" OFF)
if(ALPHA_MSVC_STATIC_RUNTIME)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()
"""


class MsvcRuntime(MudTestCase):
    def alpha(self):
        url, _ = self.lib_repo("alpha", tag="v1")
        return url, self.lib_commit("alpha", {"src/alpha.c": ALPHA_C})

    def toolchains(self):
        """The text of every toolchain file of dependency builds in this test's MUD_HOME."""
        return [path.read_text(encoding="utf-8") for path in (self.home / "toolchain").glob("*.cmake")]

    def state(self, proj):
        return json.loads((proj / ".mud" / "state.json").read_text(encoding="utf-8"))

    @unittest.skipUnless(WINDOWS, "only the MSVC runtime has a choice")
    def test_a_wrapped_project_with_the_static_runtime_gets_dependencies_built_for_it(self):
        url, rev = self.alpha()
        proj = self.make_project(
            "rt",
            {
                "mud.toml": (
                    '[package]\nname = "rt"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n\n'
                    f'[dependencies]\nalpha = {{ git = "{url}", rev = "{rev}" }}\n'
                ),
                # ccache's choice: the static runtime, its debug variant in a Debug build.
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(rt LANGUAGES C)\n"
                    'set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")\n'
                    "find_package(alpha CONFIG REQUIRED)\n"
                    "add_executable(app main.c)\n"
                    "target_link_libraries(app PRIVATE alpha::alpha)\n"
                ),
                "main.c": MAIN_C,
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "11\n", msg=repr(run))
        self.assertIn("Using the MSVC runtime library /MTd of `rt` for its dependencies", run.err)
        self.assertEqual(self.state(proj)["msvc_runtime"], {"dev": "MTd"})
        # Built first for the DLL runtime, then again for the project's.
        self.assertEqual(len(self.entries("alpha")), 2)
        self.assertTrue(any('"MultiThreadedDebug"' in text for text in self.toolchains()))

        # The next build starts from the recorded runtime: nothing is built again.
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Using the MSVC runtime", again.err)
        self.assertNotIn("alpha", again.err)

        # The release profile: the release variant, recorded on its own.
        release = self.mud("run", "--release", cwd=proj)
        self.assertOk(release)
        self.assertEqual(release.out, "11\n", msg=repr(release))
        self.assertIn("Using the MSVC runtime library /MT of `rt`", release.err)
        self.assertEqual(self.state(proj)["msvc_runtime"], {"dev": "MTd", "release": "MT"})

    @unittest.skipUnless(WINDOWS, "only the MSVC runtime has a choice")
    def test_a_dependency_that_chooses_a_runtime_itself_is_built_for_the_projects(self):
        # protobuf with abseil, both from the store and fetched: the project takes the static
        # runtime when nobody chose, and the library the DLL one.
        self.lib_repo("alpha", tag="v1")
        text = (FIXTURES / "libs/alpha/CMakeLists.txt").read_text(encoding="utf-8")
        text = text.replace("add_library(alpha src", OWN_CHOICE + "add_library(alpha src")
        self.assertIn(OWN_CHOICE, text)
        rev = self.lib_commit("alpha", {"src/alpha.c": ALPHA_C, "CMakeLists.txt": text})
        url = (self.tmp / "libs" / "alpha").as_uri()
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})
        fetched = (
            "include(FetchContent)\n"
            f"FetchContent_Declare(alpha GIT_REPOSITORY {url} GIT_TAG {rev})\n"
            "FetchContent_MakeAvailable(alpha)\n"
        )
        for name, get in (("added", "find_package(alpha CONFIG REQUIRED)\n"), ("fetched", fetched)):
            with self.subTest(name):
                proj = self.make_project(
                    name,
                    {
                        "CMakeLists.txt": "cmake_minimum_required(VERSION 3.24)\n"
                        f"project({name} LANGUAGES C)\n"
                        "if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)\n"
                        '  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")\n'
                        f"endif()\n{get}add_executable(app main.c)\n"
                        "target_link_libraries(app PRIVATE alpha::alpha)\n",
                        "main.c": MAIN_C,
                    },
                )
                if name == "added":
                    self.assertOk(self.mud("add", "alpha", cwd=proj))
                run = self.mud("run", cwd=proj)
                self.assertOk(run)
                self.assertEqual(run.out, "11\n", msg=repr(run))
                self.assertIn("Using the MSVC runtime library /MTd", run.err)
                self.assertNotIn("Using FetchContent", run.err)

    @unittest.skipUnless(WINDOWS, "only the MSVC runtime has a choice")
    def test_a_target_with_its_own_runtime_is_followed_by_most_compile_commands(self):
        # A project that sets the runtime per target: its dependencies follow the one most
        # sources compile with, and mud says that the others cannot link them.
        url, rev = self.alpha()
        proj = self.make_project(
            "mixed",
            {
                "mud.toml": (
                    '[package]\nname = "mixed"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n\n'
                    f'[dependencies]\nalpha = {{ git = "{url}", rev = "{rev}" }}\n'
                ),
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    "project(mixed LANGUAGES C)\n"
                    "find_package(alpha CONFIG REQUIRED)\n"
                    "add_executable(app main.c one.c two.c)\n"
                    'set_property(TARGET app PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")\n'
                    "target_link_libraries(app PRIVATE alpha::alpha)\n"
                    "add_executable(tool tool.c)\n"
                ),
                "main.c": MAIN_C,
                "one.c": "int one(void) { return 1; }\n",
                "two.c": "int two(void) { return 2; }\n",
                "tool.c": "int main(void) { return 0; }\n",
            },
        )
        run = self.mud("run", "--bin", "app", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "11\n", msg=repr(run))
        self.assertIn("`mixed` compiles with more than one MSVC runtime library", run.err)
        self.assertIn("/MDd in 1, /MTd in 3 compile commands", run.err)
        self.assertEqual(self.state(proj)["msvc_runtime"], {"dev": "MTd"})

    @unittest.skipUnless(WINDOWS, "only the MSVC runtime has a choice")
    def test_a_runtime_chosen_by_a_configure_that_ninja_ran_is_followed(self):
        # An edit of CMakeLists.txt alone: Ninja configures, and mud has looked up no compiler.
        url, rev = self.alpha()
        for name, toolchain in (("plain", ""), ("target", 'toolchain = "target.cmake"\n')):
            with self.subTest(name):
                lists = (
                    "cmake_minimum_required(VERSION 3.15)\n"
                    f"project({name} LANGUAGES C CXX)\n"
                    "find_package(alpha CONFIG REQUIRED)\n"
                    "add_executable(app main.c)\n"
                    "target_link_libraries(app PRIVATE alpha::alpha)\n"
                )
                proj = self.make_project(name, {
                    "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                                f'[cmake]\nroot = "CMakeLists.txt"\n{toolchain}\n'
                                f'[dependencies]\nalpha = {{ git = "{url}", rev = "{rev}" }}\n',
                    "CMakeLists.txt": lists,
                    "target.cmake": "set(CMAKE_SYSTEM_NAME Windows)\n",
                    "main.c": MAIN_C,
                })
                run = self.mud("run", cwd=proj)
                self.assertOk(run)
                self.assertNotIn("Using the MSVC runtime", run.err)
                self.assertEqual("for Windows" in run.err, bool(toolchain), msg=repr(run))

                (proj / "CMakeLists.txt").write_text(lists.replace(
                    "find_package", 'set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")\n'
                                    "find_package"), encoding="utf-8")
                run = self.mud("run", cwd=proj)
                self.assertOk(run)
                self.assertEqual(run.out, "11\n", msg=repr(run))
                self.assertIn(f"Using the MSVC runtime library /MTd of `{name}` for its dependencies", run.err)
                self.assertEqual(self.state(proj)["msvc_runtime"], {"dev": "MTd"})

    def test_a_mud_project_with_the_static_runtime(self):
        url, rev = self.alpha()
        manifest = (
            '[package]\nname = "native"\nversion = "0.1.0"\n\n'
            f'[dependencies]\nalpha = {{ git = "{url}", rev = "{rev}" }}\n'
        )
        proj = self.make_project(
            "native",
            {
                "mud.toml": manifest,
                "src/main.cpp": (
                    '#include <iostream>\n#include "alpha/alpha.h"\n'
                    "int main() { std::cout << alpha_value() << '\\n'; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "11\n", msg=repr(run))
        self.assertEqual(len(self.entries("alpha")), 1)

        (proj / "mud.toml").write_text(manifest.replace("\n\n[dependencies]", '\n\n[build]\nmsvc-runtime = "static"\n\n[dependencies]'), encoding="utf-8")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "11\n", msg=repr(run))
        own = (proj / ".mud" / "toolchain" / "dev.cmake").read_text(encoding="utf-8")
        if WINDOWS:
            # The project and its dependency both link the static runtime: a second entry.
            self.assertIn('set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDebug")', own)
            self.assertEqual(len(self.entries("alpha")), 2)
            self.assertTrue(any('"MultiThreadedDebug"' in text for text in self.toolchains()))
            self.assertNotIn("Using the MSVC runtime", run.err)
        else:
            # Without the MSVC runtime the setting changes nothing, the build keys included.
            self.assertNotIn("CMAKE_MSVC_RUNTIME_LIBRARY", own)
            self.assertEqual(len(self.entries("alpha")), 1)
            self.assertFalse(any("CMAKE_MSVC_RUNTIME_LIBRARY" in text for text in self.toolchains()))
            self.assertNotIn("msvc_runtime", self.state(proj))


if __name__ == "__main__":
    unittest.main()
