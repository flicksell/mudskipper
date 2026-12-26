"""End-to-end tests: a library that is itself a mud project, as a dependency (manifest.md, "A mud
project as a dependency"; generated-cmake.md, "A package built as a dependency")."""

import os
from pathlib import Path

from mudtest import MudTestCase


def app_manifest(deps, name="app"):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\n{deps}\n'


APP_MAIN = (
    "#include <cstdio>\n"
    '#include "greet/greet.hpp"\n'
    'int main() { std::printf("greet=%d\\n", greet::value()); return 0; }\n'
)

# A mud library that depends on the index library basic-leaf. What would fail if mud built
# more of it than its library is there too: a test and an executable that do not compile, a
# dev-dependency and an override that do not exist, and a lockfile that does not parse.
GREET = {
    "mud.toml": (
        '[package]\nname = "greet"\nversion = "1.2.0"\ncpp = 17\n\n'
        '[build]\ndefines = ["GREET_BUILT=1"]\n\n'
        '[dependencies]\nbasic-leaf = "1.0"\n\n'
        '[dev-dependencies]\nno-such-library = "1"\n\n'
        '[overrides]\nanother-missing-library = { git = "file:///nowhere" }\n'
    ),
    "mud.lock": "this is not a lockfile\n",
    "include/greet/greet.hpp": "#pragma once\nnamespace greet { int value(); }\n",
    "src/greet.cpp": (
        '#include "greet/greet.hpp"\n'
        '#include "basic_leaf.hpp"\n'
        "#ifndef GREET_BUILT\n#error [build] defines apply when built as a dependency\n#endif\n"
        # MSVC keeps __cplusplus at 199711L unless /Zc:__cplusplus is given; _MSVC_LANG is right.
        "#ifdef _MSVC_LANG\n#define GREET_STD _MSVC_LANG\n#else\n#define GREET_STD __cplusplus\n#endif\n"
        "#if GREET_STD != 201703L\n#error built with its own standard\n#endif\n"
        "int greet::value() { return basic_leaf_value() + 1000; }\n"
    ),
    "src/main.cpp": "#error the executable of a dependency is not built\n",
    "tests/greet.cpp": "#error the tests of a dependency are not built\n",
}


class MudProjectDependency(MudTestCase):
    def setUp(self):
        super().setUp()
        self.leaf_url, self.leaf_rev = self.lib_repo("basic-leaf")
        self.registry(
            {
                "basic-leaf": {
                    "version": "1.0.0",
                    "git": self.leaf_url,
                    "tag": "v1",
                    "rev": self.leaf_rev,
                }
            }
        )

    def repo(self, name, files):
        """A git repository of `files` in <tmp>/libs/<name>. Returns its URL and commit."""
        repo = self.make_project(Path("libs") / name, files)
        self._git(repo, "init", "--quiet")
        self._git(repo, "config", "uploadpack.allowAnySHA1InWant", "true")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", name)
        return repo.as_uri(), self._git(repo, "rev-parse", "HEAD")

    def app(self, deps, main=APP_MAIN):
        return self.make_project("app", {"mud.toml": app_manifest(deps), "src/main.cpp": main})

    def test_a_mud_library_from_git_links_with_its_dependencies(self):
        url, rev = self.repo("greet", GREET)
        proj = self.app(f'greet = {{ git = "{url}", rev = "{rev}" }}')
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=1042\n")

        # Its own dependency is a package of the project's graph, pinned in the project's lockfile.
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('name = "basic-leaf"\nversion = "1.0.0"\n', lock)
        self.assertIn(f'name = "greet"\nsource = "git+{url}?rev={rev}#{rev}"\n', lock)
        self.assertNotIn("no-such-library", lock)
        [leaf] = self.entries("basic-leaf")
        [greet] = self.entries("greet")
        self.assertEqual(greet.meta["deps"], {"basic-leaf": leaf.meta["key"]})
        self.assertEqual(greet.meta["default_targets"], ["greet::greet"])
        config = greet.path / "lib" / "cmake" / "greet"
        self.assertTrue((config / "greet-config-version.cmake").is_file())
        text = (config / "greet-config.cmake").read_text(encoding="utf-8")
        self.assertIn('find_dependency("basic-leaf" CONFIG)', text)
        self.assertTrue((greet.path / "include" / "greet" / "greet.hpp").is_file())
        self.assertEqual(list((self.home / "build").glob("greet-*")), [])

        # A second build has nothing to do.
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Building greet", again.err)

    def test_the_project_settles_a_package_the_library_asks_for(self):
        url, rev = self.repo("greet", GREET)
        fork = self.tmp / "libs" / "basic-leaf"
        (fork / "src" / "basic_leaf.cpp").write_text(
            '#include "basic_leaf.hpp"\nint basic_leaf_value() { return 7; }\n', encoding="utf-8"
        )
        self._git(fork, "commit", "--quiet", "--all", "--message", "seven")
        seven = self._git(fork, "rev-parse", "HEAD")
        proj = self.app(
            f'greet = {{ git = "{url}", rev = "{rev}" }}\n\n[overrides]\n'
            f'basic-leaf = {{ git = "{self.leaf_url}", rev = "{seven}" }}'
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=1007\n")

    def test_a_mud_library_with_a_sources_dependency(self):
        be_url, be_rev = self.lib_repo("be-sources")
        files = dict(GREET)
        files["mud.toml"] = (
            '[package]\nname = "greet"\nversion = "1.2.0"\ncpp = 17\n\n'
            '[build]\ndefines = ["GREET_BUILT=1"]\n\n'
            "[dependencies]\n"
            'basic-leaf = "1.0"\n'
            f'be-sources = {{ git = "{be_url}", rev = "{be_rev}", build = "sources", sources = {{ '
            'files = ["src/*.c", "platform/*.c"], include = ["include"], '
            'defines = ["BE_SOURCES_BASE=1"] } }\n'
        )
        files["src/greet.cpp"] = (
            '#include "greet/greet.hpp"\n'
            '#include "basic_leaf.hpp"\n'
            '#include "be_sources/answer.h"\n'
            "int greet::value() { return basic_leaf_value() + be_sources_answer() * 1000; }\n"
        )
        url, rev = self.repo("greet", files)
        proj = self.app(f'greet = {{ git = "{url}", rev = "{rev}" }}')
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        # be_sources_answer() is BE_SOURCES_BASE + 2.
        self.assertEqual(run.out, "greet=3042\n")
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn(f'name = "be-sources"\nsource = "git+{be_url}?rev={be_rev}#{be_rev}"\n', lock)

    def test_a_wrapped_mud_project_is_built_by_its_own_cmake(self):
        url, rev = self.repo(
            "greet",
            {
                "mud.toml": (
                    '[package]\nname = "greet"\nversion = "1.0.0"\n\n'
                    '[cmake]\nroot = "CMakeLists.txt"\noptions = { GREET_OFFSET = "2000" }\n\n'
                    '[dependencies]\nbasic-leaf = "1.0"\n'
                ),
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(greet LANGUAGES CXX)\n"
                    "find_package(basic-leaf REQUIRED)\n"
                    'set(GREET_OFFSET "0" CACHE STRING "")\n'
                    "add_library(greet src/greet.cpp)\n"
                    "target_compile_definitions(greet PRIVATE GREET_OFFSET=${GREET_OFFSET})\n"
                    "target_include_directories(greet PUBLIC\n"
                    "  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)\n"
                    "target_link_libraries(greet PUBLIC basic-leaf::basic-leaf)\n"
                    "install(TARGETS greet EXPORT greet-targets ARCHIVE DESTINATION lib)\n"
                    "install(DIRECTORY include/ DESTINATION include)\n"
                    "install(EXPORT greet-targets NAMESPACE greet:: DESTINATION lib/cmake/greet)\n"
                    'file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/greet-config.cmake"\n'
                    '  "include(CMakeFindDependencyMacro)\\nfind_dependency(basic-leaf)\\n"\n'
                    '  "include(\\"\\${CMAKE_CURRENT_LIST_DIR}/greet-targets.cmake\\")\\n")\n'
                    'install(FILES "${CMAKE_CURRENT_BINARY_DIR}/greet-config.cmake" '
                    "DESTINATION lib/cmake/greet)\n"
                ),
                "include/greet/greet.hpp": "#pragma once\nnamespace greet { int value(); }\n",
                "src/greet.cpp": (
                    '#include "greet/greet.hpp"\n#include "basic_leaf.hpp"\n'
                    "int greet::value() { return basic_leaf_value() + GREET_OFFSET; }\n"
                ),
            },
        )
        proj = self.app(f'greet = {{ git = "{url}", rev = "{rev}" }}')
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "greet=2042\n")
        [leaf] = self.entries("basic-leaf")
        [greet] = self.entries("greet")
        self.assertEqual(greet.meta["deps"], {"basic-leaf": leaf.meta["key"]})

    def test_a_mud_project_without_a_library_cannot_be_a_dependency(self):
        url, rev = self.repo(
            "tool",
            {
                "mud.toml": '[package]\nname = "tool"\nversion = "1.0.0"\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        proj = self.app(f'tool = {{ git = "{url}", rev = "{rev}" }}', main="int main() {}\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`tool` is a mud project without a library", err)
        self.assertIn("only a library can be a dependency", help_line)

    def test_a_workspace_root_is_built_without_the_files_of_its_members(self):
        member = {
            "mud.toml": '[package]\nname = "extra"\nversion = "0.1.0"\n\n'
            '[build]\ndefines = ["EXTRA=1"]\n',
            "src/main.cpp": "#ifndef EXTRA\n#error built without its own settings\n#endif\n"
            "int main() { return 0; }\n",
        }
        self.make_project(
            "ws",
            {
                "mud.toml": '[workspace]\nmembers = ["plugins/*"]\n\n'
                '[package]\nname = "greet"\nversion = "0.1.0"\n\n[lib]\nsources = ["**/*.cpp"]\n',
                "include/greet/greet.hpp": "#pragma once\nnamespace greet { int value(); }\n",
                "src/greet.cpp": '#include "greet/greet.hpp"\nint greet::value() { return 5; }\n',
                **{f"plugins/extra/{path}": text for path, text in member.items()},
            },
        )
        self.assertOk(self.mud("build", cwd=self.tmp / "ws"))
        proj = self.app('greet = { path = "../ws" }')
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "greet=5\n")

    def test_the_dependency_name_is_the_package_name(self):
        url, rev = self.repo("greet", GREET)
        proj = self.app(f'hello = {{ git = "{url}", rev = "{rev}" }}', main="int main() {}\n")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`hello` is the mud package `greet`", err)
        self.assertIn("greet = { ... }", help_line)

    def test_two_libraries_that_ask_for_a_package_differently(self):
        header = "#pragma once\ninline int {0}() {{ return 1; }}\n"
        first_url, first_rev = self.repo(
            "first",
            {
                "mud.toml": '[package]\nname = "first"\nversion = "1.0.0"\n\n'
                '[dependencies]\nbasic-leaf = "1.0"\n',
                "include/first.hpp": header.format("first"),
            },
        )
        second_url, second_rev = self.repo(
            "second",
            {
                "mud.toml": '[package]\nname = "second"\nversion = "1.0.0"\n\n'
                '[dependencies]\nbasic-leaf = { version = "1.0", options = { X = "1" } }\n',
                "include/second.hpp": header.format("second"),
            },
        )
        proj = self.app(
            f'first = {{ git = "{first_url}", rev = "{first_rev}" }}\n'
            f'second = {{ git = "{second_url}", rev = "{second_rev}" }}',
            main="int main() {}\n",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("ask for `basic-leaf` in different ways", err)
        self.assertIn("[overrides]", help_line)

    def test_a_lowest_version_holds_for_a_package_that_is_built_already(self):
        # The index has basic-leaf 1.0.0. What was built before the library that asks for 2.0
        # does not decide: here another library had the package built.
        mid_url, mid_rev = self.lib_repo("basic-mid")
        entry = {"git": self.leaf_url, "tag": "v1", "rev": self.leaf_rev}
        self.registry(
            {
                "basic-leaf": {"version": "1.0.0", **entry},
                "basic-mid": {"version": "1.0.0", "git": mid_url, "rev": mid_rev},
            }
        )
        libraries = {}
        for name, version in (("asks-one", "1.0"), ("asks-two", "2.0")):
            url, rev = self.repo(
                name,
                {
                    "mud.toml": f'[package]\nname = "{name}"\nversion = "1.0.0"\n\n'
                    f'[dependencies]\nbasic-leaf = "{version}"\n',
                    f"include/{name}.hpp": "#pragma once\n",
                },
            )
            libraries[name] = f'{name} = {{ git = "{url}", rev = "{rev}" }}'
        two = libraries["asks-two"]
        for first in ("", 'basic-mid = "1.0"\n', libraries["asks-one"] + "\n"):
            with self.subTest(first=first):
                proj = self.app(first + two, main="int main() {}\n")
                failed = self.mud("build", cwd=proj)
                self.assertExit(failed, 2)
                self.assertIn(
                    "error: `asks-two`: `basic-leaf` asks for version 2.0 or higher, but the index has 1.0.0",
                    failed.err,
                )


class LibraryOnDisk(MudTestCase):
    """Libraries used from a folder on this machine."""

    def library(self, name, files, rest=""):
        self.make_project(name, {"mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n{rest}', **files})

    def test_a_c_project_links_a_library_written_in_cpp(self):
        self.library(
            "words",
            {
                "include/words.h": (
                    "#ifdef __cplusplus\nextern \"C\"\n#endif\nint words_total(int count);\n"
                ),
                "src/words.cpp": (
                    '#include "words.h"\n#include <string>\n#include <vector>\n'
                    "int words_total(int count) {\n"
                    '  std::vector<std::string> words(count, "four");\n  int total = 0;\n'
                    "  for (const auto& word : words) total += static_cast<int>(word.size());\n"
                    "  return total;\n}\n"
                ),
            },
        )
        proj = self.make_project(
            "app",
            {
                "mud.toml": app_manifest('words = { path = "../words" }'),
                "src/main.c": (
                    '#include <stdio.h>\n#include "words.h"\n'
                    'int main(void) { printf("total=%d\\n", words_total(3)); return 0; }\n'
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "total=12\n")

    def test_the_script_of_a_library_sees_the_profile(self):
        self.library(
            "mode",
            {
                "include/mode.h": "const char* mode();\n",
                "src/mode.cpp": '#include "mode.h"\nconst char* mode() { return MODE; }\n',
                "build.cmake": (
                    'target_compile_definitions(${MUD_LIB} PRIVATE "MODE=\\"${MUD_PROFILE}\\"")\n'
                ),
            },
        )
        proj = self.app_printing_mode()
        for args, printed in (((), "mode=dev\n"), (("--release",), "mode=release\n")):
            run = self.mud("run", *args, cwd=proj)
            self.assertOk(run)
            self.assertEqual(run.out, printed)

    def app_printing_mode(self, settings=""):
        return self.make_project(
            "app",
            {
                "mud.toml": app_manifest(f'mode = {{ path = "../mode"{settings} }}'),
                "src/main.cpp": (
                    '#include <cstdio>\n#include "mode.h"\n'
                    'int main() { std::printf("mode=%s\\n", mode()); return 0; }\n'
                ),
            },
        )

    def test_a_header_that_is_a_link_is_installed_as_what_it_leads_to(self):
        self.library(
            "mode",
            {
                "src/mode.h": '#include "sub/detail/value.h"\ninline const char* mode() { return VALUE; }\n',
                "src/detail/inner.h": '#define VALUE "linked"\n',
                "src/other.cpp": "int other() { return 0; }\n",
                "include/sub/plain.h": "\n",
            },
        )
        root = self.tmp / "mode"
        try:
            (root / "include" / "mode.h").symlink_to(Path("../src/mode.h"))
            (root / "include" / "sub" / "detail").symlink_to(Path("../../src/detail"), target_is_directory=True)
            (root / "src" / "detail" / "value.h").symlink_to("inner.h")
            # Leads back to its own folder.
            (root / "src" / "detail" / "again").symlink_to(".", target_is_directory=True)
        except OSError:
            self.skipTest("this user may not make symbolic links")
        for settings in (
            "",
            ', build = "sources", sources = { files = ["src/other.cpp"], include = ["include", "src"], '
            'headers = ["include/mode.h", "src/detail/value.h"] }',
        ):
            with self.subTest(settings=settings):
                if settings:
                    header = root / "src" / "mode.h"
                    header.write_text(
                        header.read_text(encoding="utf-8").replace("sub/detail", "detail"),
                        encoding="utf-8",
                    )
                    self.assertOk(self.mud("clean", cwd=self.tmp / "app"))
                run = self.mud("run", cwd=self.app_printing_mode(settings))
                self.assertOk(run)
                self.assertEqual(run.out, "mode=linked\n")
        for entry in self.entries("mode"):
            links = [path for path in (entry.path / "include").rglob("*") if path.is_symlink()]
            self.assertEqual(links, [])

    def test_a_folder_that_is_a_link_is_used_when_it_stays_in_the_library(self):
        self.library(
            "mode",
            {
                "public/mode.h": "const char* mode();\n",
                "src/mode.cpp": '#include "mode.h"\nconst char* mode() { return "public"; }\n',
            },
        )
        root = self.tmp / "mode"
        elsewhere = self.tmp / "elsewhere"
        elsewhere.mkdir()
        try:
            (root / "include").symlink_to("public", target_is_directory=True)
        except OSError:
            self.skipTest("this user may not make symbolic links")
        proj = self.app_printing_mode()
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "mode=public\n")
        [entry] = self.entries("mode")
        self.assertFalse((entry.path / "include").is_symlink())

        # A source, then a header, that a link takes from outside the library.
        if os.name != "nt":  # cl names the headers of an object, not its source
            (root / "src" / "mode.cpp").rename(elsewhere / "mode.cpp")
            (root / "src" / "linked").symlink_to(elsewhere, target_is_directory=True)
            self.assertOk(self.mud("build", cwd=root))
            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            err, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertIn("`mode` is built from ", err)
            self.assertIn("which a link leads out of its folder", err)
            self.assertIn("its own folder alone", help_line)
            (root / "src" / "linked").unlink()
            (elsewhere / "mode.cpp").rename(root / "src" / "mode.cpp")
        (root / "public" / "mode.h").rename(elsewhere / "mode.h")
        (root / "public" / "mode.h").symlink_to(elsewhere / "mode.h")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertRegex(err, "a link (that )?leads out of its folder")
        self.assertIn("its own folder alone", help_line)

    def test_an_option_the_generated_build_hides_is_refused_in_the_entry(self):
        self.library("mode", {"include/mode.h": 'inline const char* mode() { return "x"; }\n'})
        run = self.mud("build", cwd=self.app_printing_mode(", options = { CMAKE_CXX_EXTENSIONS = true }"))
        self.assertExit(run, 1)
        self.assertIn("the option `CMAKE_CXX_EXTENSIONS` of `mode` would have no effect", run.err)

    def test_a_script_may_add_a_source_of_the_other_language(self):
        for language, other in (("cpp", "c"), ("c", "cpp")):
            proj = self.make_project(
                f"adds-{other}",
                {
                    "mud.toml": f'[package]\nname = "adds-{other}"\nversion = "0.1.0"\n',
                    f"src/main.{language}": (
                        "#include <stdio.h>\n#ifdef __cplusplus\nextern \"C\"\n#endif\nint made(void);\n"
                        'int main(void) { printf("made=%d\\n", made()); return 0; }\n'
                    ),
                    "build.cmake": (
                        f'set(made "${{CMAKE_BINARY_DIR}}/made.{other}")\n'
                        'file(WRITE "${made}" "#ifdef __cplusplus\\nextern \\"C\\"\\n#endif\\n'
                        'int made(void) { return 7; }\\n")\n'
                        'target_sources(${MUD_BINS} PRIVATE "${made}")\n'
                    ),
                },
            )
            run = self.mud("run", cwd=proj)
            self.assertOk(run)
            self.assertEqual(run.out, "made=7\n")
