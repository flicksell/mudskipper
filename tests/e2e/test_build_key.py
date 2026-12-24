"""A store entry is used again only when all it was built from is the same: docs/contracts/store.md,
"Build key". Each test changes one thing between two builds that share a store."""

import os
import re
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

from mudtest import MudTestCase

# A library of the platform, by the names mud knows the platform's libraries by (the compiler's
# runtime), that no package installs. Only the Linux machines of the CI may have a file put into
# /usr for a test.
PLATFORM_LIBRARY = Path("/usr/lib/libclang_rt.mudtest.a")
CAN_CHANGE_THE_PLATFORM = sys.platform == "linux" and os.environ.get("GITHUB_ACTIONS") == "true"

INSTALL = """
install(TARGETS {targets} EXPORT {name}Targets ARCHIVE DESTINATION lib)
install(EXPORT {name}Targets NAMESPACE {name}:: FILE {name}Config.cmake DESTINATION lib/cmake/{name})
"""
# What the library `probe` says is what its configure found.
PROBE_FIND = """
find_library(PROBE_PLATFORM NAMES clang_rt.mudtest)
set(PROBE_VALUE 0)
if(PROBE_PLATFORM)
  file(STRINGS "${PROBE_PLATFORM}" PROBE_VALUE)
endif()
"""


class BuildKey(MudTestCase):
    def repo(self, name, files, tag="v1.0"):
        folder = self.make_project(Path("libs") / name, files)
        self._git(folder, "init", "--quiet")
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", name)
        self._git(folder, "tag", tag)
        return {"git": folder.as_uri(), "rev": self._git(folder, "rev-parse", "HEAD")}

    def app(self, name, dependencies, function):
        return self.make_project(
            name,
            {
                "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n{dependencies}\n',
                "src/main.c": f"#include <stdio.h>\nint {function}(void);\n"
                f'int main(void) {{ printf("%d\\n", {function}()); return 0; }}\n',
            },
        )

    def value(self, project, **environment):
        ran = self.mud("run", cwd=project, env=dict(self.env(), **environment))
        self.assertOk(ran)
        self.built = re.search(r"Building \w+ 1\.0$", ran.err, re.M) is not None  # a library
        return ran.out.strip()

    def fresh(self, project):
        """Forgets what the project itself has built, so that its dependencies are resolved."""
        shutil.rmtree(project / ".mud", ignore_errors=True)
        return project

    def chain(self):
        """`pair` exports two libraries that define one function; the `sources` recipe of `user`
        links whichever of them its entry's `targets` names."""
        pair = self.repo(
            "pair",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(pair C)\n"
                "add_library(one STATIC one.c)\nadd_library(two STATIC two.c)\n"
                + INSTALL.format(name="pair", targets="one two"),
                "one.c": "int pair(void) { return 1; }\n",
                "two.c": "int pair(void) { return 2; }\n",
            },
        )
        user = self.repo(
            "user", {"user.h": "int user(void);\n", "user.c": "int pair(void);\nint user(void) { return pair(); }\n"}
        )
        recipe = {"files": ["user.c"], "include": ["."], "headers": ["user.h"], "deps": ["pair"]}
        self.user = {**user, "version": "1.0", "build": "sources", "sources": recipe}
        self.pair = {**pair, "version": "1.0", "targets": ["pair::one"]}

    def test_what_a_sources_build_links(self):
        self.chain()
        self.registry({"pair": self.pair, "user": self.user})
        project = self.app("links", 'user = "1.0"', "user")
        self.assertEqual(self.value(project), "1")

        self.registry({"pair": {**self.pair, "targets": ["pair::two"]}, "user": self.user})
        self.assertEqual(self.value(self.fresh(project)), "2")
        self.assertEqual(len(self.entries("user")), 2)
        self.assertEqual(len(self.entries("pair")), 1)  # it only says how `pair` is used

        # Back again: both builds are there.
        self.registry({"pair": self.pair, "user": self.user})
        self.assertEqual(self.value(self.fresh(project)), "1")
        self.assertFalse(self.built)

    def test_the_version_a_sources_build_says_it_is(self):
        self.chain()
        self.registry({"pair": self.pair, "user": self.user})
        source = f'user = {{ git = "{self.user["git"]}", rev = "{self.user["rev"]}" }}'
        self.assertEqual(self.value(self.app("unversioned", source, "user")), "1")

        # The same source as the index's version 1.0, which its package has to say.
        project = self.make_project(
            "versioned",
            {
                "mud.toml": '[package]\nname = "versioned"\nversion = "0.1.0"\n\n'
                '[cmake]\nroot = "CMakeLists.txt"\n\n[dependencies]\nuser = "1.0"\n',
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(versioned C)\n"
                "find_package(user 1.0 REQUIRED)\nadd_executable(versioned main.c)\n"
                "target_link_libraries(versioned user::user)\n",
                "main.c": '#include <stdio.h>\n#include "user.h"\n'
                'int main(void) { printf("%d\\n", user()); return 0; }\n',
            },
        )
        self.assertEqual(self.value(project), "1")

    def test_the_vulkan_sdk_a_configure_was_given(self):
        probe = self.repo(
            "probe",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(probe C)\n"
                # Its own, so that nothing of the machine's is found, whatever that has.
                'set(Vulkan_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "")\n'
                'set(Vulkan_LIBRARY "${CMAKE_CURRENT_SOURCE_DIR}/probe.c" CACHE FILEPATH "")\n'
                "find_package(Vulkan QUIET)\nadd_library(probe STATIC probe.c)\n"
                + INSTALL.format(name="probe", targets="probe"),
                "probe.c": "int probe(void) { return 1; }\n",
            },
        )
        self.registry({"probe": {**probe, "version": "1.0"}})
        project = self.app("vulkan", 'probe = "1.0"', "probe")
        without = {"VULKAN_SDK": ""}
        self.value(project, **without)
        self.assertTrue(self.built)
        # Of a project that is up to date otherwise.
        self.value(project, VULKAN_SDK=str(self.tmp / "sdk"))
        self.assertTrue(self.built)
        self.assertEqual(len(self.entries("probe")), 2)
        self.value(self.fresh(project), **without)
        self.assertFalse(self.built)
        self.value(self.fresh(project), VULKAN_SDK=str(self.tmp / "sdk"))
        self.assertFalse(self.built)
        self.assertEqual(len(self.entries("probe")), 2)

        # An update leaves the SDK where it is, or moves a link.
        def make_sdk(folder, version):
            header = self.tmp / folder / "include" / "vulkan" / "vulkan_core.h"
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_text(f"#define VK_HEADER_VERSION {version}\n", encoding="utf-8")

        for version, builds in ((1, True), (2, True), (2, False), (1, False)):
            with self.subTest(version=version, builds=builds):
                make_sdk("sdk", version)
                self.value(project, VULKAN_SDK=str(self.tmp / "sdk"))
                self.assertEqual(self.built, builds)
        if os.name == "nt":
            return  # a link needs a right there that not every user has
        link = self.tmp / "current"
        for version in (3, 4):
            make_sdk(f"sdk-{version}", version)
            link.unlink(missing_ok=True)
            link.symlink_to(self.tmp / f"sdk-{version}")
            self.value(project, VULKAN_SDK=str(link))
            self.assertTrue(self.built)

    def test_what_a_dependency_takes_from_the_vulkan_sdk(self):
        """The SDK's folder is the machine's Vulkan for what looked Vulkan up and what is built
        against that, and no leak (interception.md, "Leak checks")."""
        loader = "vulkan-1" if os.name == "nt" else "vulkan"
        made = self.make_project("made", {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(made C)\n"
                              f"add_library({loader} STATIC v.c)\n",
            "v.c": "int fake_vulkan(void) { return 42; }\n"})
        self.assertOk(self.mud("build", cwd=made))
        sdk = self.make_project("sdk", {
            "macOS/include/vulkan/vulkan.h": '#include "vulkan_core.h"\n',
            "macOS/include/vulkan/vulkan_core.h": "#define VK_HEADER_VERSION 7\nint fake_vulkan(void);\n",
            "MoltenVK/include/MoltenVK/mvk_vulkan.h": "",
            # A framework, which CMake looks for before a library in every folder it searches.
            "MoltenVK/dylib/macOS/MoltenVK.xcframework/Info.plist": "",
            "macOS/lib/keep": ""})
        for file in (made / ".mud" / "build" / "dev").iterdir():
            if file.suffix in (".a", ".lib"):
                shutil.copy(file, sdk / "macOS" / "lib" / file.name)
        environment = {"VULKAN_SDK": str(sdk / "macOS")}

        # Its package names the SDK's files, so what uses it reads them without a lookup.
        look = "find_package(Vulkan REQUIRED{})\n".format(
            " COMPONENTS MoltenVK" if sys.platform == "darwin" else "")
        draw = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(draw C)\n" + look +
            "add_library(draw STATIC draw.c)\n"
            "target_include_directories(draw PUBLIC ${Vulkan_INCLUDE_DIRS})\n"
            "target_link_libraries(draw PUBLIC ${Vulkan_LIBRARIES})\n"
            + INSTALL.format(name="draw", targets="draw"),
            "draw.c": "#include <vulkan/vulkan.h>\nint draw(void) { return fake_vulkan(); }\n",
        }
        scene = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(scene C)\n"
            "find_package(draw REQUIRED)\nadd_library(scene STATIC scene.c)\n"
            "target_link_libraries(scene PUBLIC draw::draw)\n"
            + INSTALL.format(name="scene", targets="scene").replace(
                "FILE sceneConfig", "FILE sceneTargets")
            + 'install(FILES sceneConfig.cmake DESTINATION lib/cmake/scene)\n',
            "sceneConfig.cmake": "find_package(draw REQUIRED)\n"
            'include("${CMAKE_CURRENT_LIST_DIR}/sceneTargets.cmake")\n',
            "scene.c": "#include <vulkan/vulkan.h>\nint draw(void);\n"
            "int scene(void) { return draw() + VK_HEADER_VERSION; }\n",
        }
        # One that takes the SDK's header without looking Vulkan up: its key does not say which.
        sneak = {
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(sneak C)\n"
            f'find_path(SNEAK_DIR vulkan/vulkan.h PATHS "{(sdk / "macOS/include").as_posix()}" NO_DEFAULT_PATH)\n'
            "add_library(sneak STATIC sneak.c)\n" + INSTALL.format(name="sneak", targets="sneak"),
            "sneak.c": "int sneak(void) { return 1; }\n",
        }
        self.registry({name: {**self.repo(name, files), "version": "1.0"}
                       for name, files in (("draw", draw), ("scene", scene), ("sneak", sneak))})
        self.assertEqual(self.value(self.app("view", 'scene = "1.0"', "scene"), **environment), "49")
        refused = self.mud("build", cwd=self.app("sneaks", 'sneak = "1.0"', "sneak"),
                           env=dict(self.env(), **environment))
        self.assertExit(refused, 1)
        self.assertIn("`sneak` picked up", refused.err)

    def platform_library(self, content):
        """Puts `content` into PLATFORM_LIBRARY, or removes it."""
        if content is None:
            command = ["sudo", "-n", "rm", "-f", str(PLATFORM_LIBRARY)]
        else:
            command = ["sudo", "-n", "tee", str(PLATFORM_LIBRARY)]
        subprocess.run(command, input=content, text=True, stdout=subprocess.DEVNULL, check=True)

    @unittest.skipUnless(CAN_CHANGE_THE_PLATFORM, "puts a file into /usr/lib: Linux in the CI only")
    def test_a_platform_library_that_changed_or_is_gone(self):
        self.addCleanup(self.platform_library, None)
        probe = self.repo(
            "probe",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(probe C)\n"
                + PROBE_FIND
                + "add_library(probe STATIC probe.c)\n"
                "target_compile_definitions(probe PRIVATE VALUE=${PROBE_VALUE})\n"
                + INSTALL.format(name="probe", targets="probe"),
                "probe.c": "int probe(void) { return VALUE; }\n",
            },
        )
        self.registry({"probe": {**probe, "version": "1.0"}})
        project = self.app("platform", 'probe = "1.0"', "probe")
        for content, entries, builds in (
            ("1\n", 1, True),
            ("2\n", 2, True),
            (None, 3, True),
            ("1\n", 3, False),
        ):
            with self.subTest(content=content, entries=entries):
                self.platform_library(content)
                self.assertEqual(self.value(project), (content or "0").strip())
                self.assertEqual(self.built, builds)
                self.assertEqual(self.value(self.fresh(project)), (content or "0").strip())
                self.assertFalse(self.built)
                self.assertEqual(len(self.entries("probe")), entries)

    def windowed(self):
        """A project that includes a header `probe` installs only where it finds `xcb-mudtest`."""
        probe = self.repo(
            "probe",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(probe C)\n"
                "include(cmake/xcb.cmake)\n"
                "add_library(probe STATIC probe.c)\n"
                "target_include_directories(probe INTERFACE $<INSTALL_INTERFACE:include>)\n"
                "install(FILES probe.h DESTINATION include/probe)\n"
                "if(XCB_MUDTEST)\n"
                "  install(FILES xcb.h DESTINATION include/probe)\n"
                "endif()\n" + INSTALL.format(name="probe", targets="probe"),
                "cmake/xcb.cmake": "find_library(XCB_MUDTEST NAMES xcb-mudtest)\n",
                "probe.h": "int probe(void);\n",
                "xcb.h": "int probe(void);\n",
                "probe.c": "int probe(void) { return 7; }\n",
            },
        )
        self.registry({"probe": {**probe, "version": "1.0"}})
        project = self.app("windows", 'probe = "1.0"', "probe")
        main = project / "src" / "main.c"
        main.write_text("#include <probe/xcb.h>\n" + main.read_text())
        return project

    @unittest.skipUnless(sys.platform == "linux", "only Linux's platform is made of packages")
    def test_a_platform_library_that_is_not_there_is_named(self):
        project = self.windowed()
        failed = self.mud("build", cwd=project)
        self.assertExit(failed, 1)
        self.assertIn(
            "warning: `probe` looked for libraries this machine does not have, and is built "
            "without what needs them: `xcb-mudtest`; install",
            failed.err,
        )
        lacking = "`probe` was built without what needs `xcb-mudtest`, which this machine does not have"
        self.assertIn(lacking, failed.err)
        [entry] = self.entries("probe")
        self.assertEqual(entry.meta["platform_lacks"], ["xcb-mudtest"])
        # The next build has the entry, and says it where it matters.
        failed = self.mud("build", cwd=project)
        self.assertExit(failed, 1)
        self.assertNotIn("warning", failed.err)
        self.assertIn(lacking, failed.err)

    @unittest.skipUnless(CAN_CHANGE_THE_PLATFORM, "puts files into /usr/lib: Linux in the CI only")
    def test_a_platform_library_that_is_installed_later(self):
        files = {
            "/usr/lib/libxcb-mudtest.a": "",
            "/usr/lib/pkgconfig/xcb-mudtest.pc": "Name: xcb-mudtest\nDescription: for a test\n"
            "Version: 1.0\nLibs: -L/usr/lib -lxcb-mudtest\n",
        }
        self.addCleanup(subprocess.run, ["sudo", "-n", "rm", "-f", *files], check=True)
        project = self.windowed()
        self.assertExit(self.mud("build", cwd=project), 1)
        for path, content in files.items():
            subprocess.run(["sudo", "-n", "mkdir", "-p", str(Path(path).parent)], check=True)
            subprocess.run(
                ["sudo", "-n", "tee", path], input=content, text=True, stdout=subprocess.DEVNULL, check=True
            )
        self.assertEqual(self.value(project), "7")
        self.assertTrue(self.built)
        self.assertEqual(
            sorted("platform_lacks" in entry.meta for entry in self.entries("probe")), [False, True]
        )

    @unittest.skipUnless(CAN_CHANGE_THE_PLATFORM, "puts a file into /usr/lib: Linux in the CI only")
    def test_a_platform_library_that_a_nested_build_took(self):
        # Configured while the library is built, so what it finds is not known before.
        self.addCleanup(self.platform_library, None)
        nested = self.repo(
            "nested",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(nested C)\n"
                "include(ExternalProject)\n"
                'ExternalProject_Add(inner SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/inner"\n'
                '  CMAKE_ARGS "-DOUT=${CMAKE_BINARY_DIR}/value.h" INSTALL_COMMAND "")\n'
                "add_library(nested STATIC nested.c)\nadd_dependencies(nested inner)\n"
                'target_include_directories(nested PRIVATE "${CMAKE_BINARY_DIR}")\n'
                + INSTALL.format(name="nested", targets="nested"),
                "nested.c": '#include "value.h"\nint nested(void) { return VALUE; }\n',
                "inner/CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(inner C)\n"
                + PROBE_FIND
                + 'file(WRITE "${OUT}" "#define VALUE ${PROBE_VALUE}\\n")\n',
            },
        )
        self.registry({"nested": {**nested, "version": "1.0"}})
        project = self.app("outer", 'nested = "1.0"', "nested")
        self.platform_library("1\n")
        self.assertEqual(self.value(project), "1")
        self.assertEqual(self.value(self.fresh(project)), "1")
        self.assertFalse(self.built)

        self.platform_library("2\n")
        failed = self.mud("build", cwd=project)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn(f"`nested` was built with {PLATFORM_LIBRARY} of this machine", message)
        [entry] = self.entries("nested")
        self.assertIn(f"delete {entry.path}", help_line)
        shutil.rmtree(entry.path)
        self.assertEqual(self.value(self.fresh(project)), "2")


if __name__ == "__main__":
    unittest.main()
