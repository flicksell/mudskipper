"""FetchContent declarations of the project's own CMake: docs/contracts/wrapped.md,
"FetchContent declarations". The declared sources are local git repositories and archives."""

import hashlib
import http.server
import json
import os
import re
import shutil
import sys
import tarfile
import threading
import time
import unittest
import zipfile
from pathlib import Path

import mudtest
from mudtest import MudTestCase


def _cmake(*lines):
    return "".join(line + "\n" for line in lines)


def _lock_entries(path):
    """The [[package]] tables of a lockfile, as {name: {key: value}}, read by hand so that the
    test does not depend on a TOML reader."""
    entries = {}
    current = None
    for line in path.read_text(encoding="utf-8").splitlines():
        if line == "[[package]]":
            current = {}
            continue
        match = re.fullmatch(r'([\w-]+) = (?:"(.*)"|(true|false))', line)
        if current is not None and match:
            current[match.group(1)] = match.group(2) if match.group(2) is not None else match.group(3)
            if match.group(1) == "name":
                entries[match.group(2)] = current
    return entries


BASE_MAIN = (
    "#include <cstdio>\n"
    '#include "ix_base.hpp"\n'
    'int main() { std::printf("base=%d\\n", ix_base_value()); }\n'
)


class DeclaredTestCase(MudTestCase):
    def assertNothingTaken(self, completed):
        """No declaration was resolved by this run: every one was pinned before."""
        self.assertNotRegex(completed.err, r"Using .*(, declared at |in the project's build)",
                            msg=repr(completed))


class FetchContentDeclared(DeclaredTestCase):
    def base_repo(self):
        """ix-base as a git repository: tag v1 returns 101, tag v2 (also on main) returns 202."""
        url, v1 = self.lib_repo("ix-base", tag="v1")
        v2 = self.lib_commit(
            "ix-base",
            {
                "src/ix_base.cpp": (
                    '#include "ix_base.hpp"\n'
                    "namespace { int g_ix_base_token = 202; }\n"
                    "int ix_base_value() { return g_ix_base_token; }\n"
                    "int* ix_base_instance_addr() { return &g_ix_base_token; }\n"
                ),
            },
        )
        self._git(self.tmp / "libs" / "ix-base", "tag", "v2")
        return url, v1, v2

    def declaring_project(self, name, declarations, links, main=BASE_MAIN, extra=()):
        return self.make_project(
            name,
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    f"project({name.replace('-', '_')} LANGUAGES C CXX)",
                    "include(FetchContent)",
                    *declarations,
                    *extra,
                    "add_executable(app main.cpp)",
                    f"target_link_libraries(app PRIVATE {links})",
                ),
                "main.cpp": main,
            },
        )

    def test_an_edit_configures_once_when_no_file_writes_the_declaration(self):
        """Stellarium takes six libraries through CPM.cmake, which declares from a function: every
        edit of a CMake file had its configure stop at them, and run a second time."""
        url, v1, v2 = self.base_repo()
        proj = self.declaring_project(
            "decl-function",
            [
                'file(APPEND "${CMAKE_SOURCE_DIR}/configures.txt" "x")',
                "function(add_package name url tag)",
                "  FetchContent_Declare(${name} GIT_REPOSITORY ${url} GIT_TAG ${tag})",
                "  FetchContent_MakeAvailable(${name})",
                "endfunction()",
                f"add_package(ix_base {url} {v1})",
            ],
            "ix-base",
        )
        cmake, configures = proj / "CMakeLists.txt", proj / "configures.txt"

        def edited(text):
            configures.unlink()
            time.sleep(1.1)  # past the times of what the last build wrote
            cmake.write_text(text, encoding="utf-8")
            ran = self.mud("run", cwd=proj)
            self.assertOk(ran)
            return ran

        self.assertOk(self.mud("build", cwd=proj))
        ran = edited(cmake.read_text(encoding="utf-8") + "# one more line\n")
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertEqual(configures.read_text(encoding="utf-8"), "x", msg=repr(ran))
        self.assertNothingTaken(ran)
        # What the edit declares counts, not what the last configure did.
        ran = edited(cmake.read_text(encoding="utf-8").replace(v1, v2))
        self.assertEqual(ran.out, "base=202\n", msg=repr(ran))

    def test_no_manifest_index_library_is_built_at_the_declared_tag(self):
        url, v1, v2 = self.base_repo()
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.declaring_project(
            "decl-index",
            [
                "FetchContent_Declare(",
                "  my_base",
                f"  GIT_REPOSITORY {url}",
                "  GIT_TAG v2",
                ")",
                "set(IX_BASE_SOMETHING OFF)",
                "FetchContent_MakeAvailable(my_base)",
                'if(NOT my_base_POPULATED OR NOT EXISTS "${my_base_SOURCE_DIR}/IX_BASE_SOURCE_MARKER.txt"',
                '   OR NOT IS_DIRECTORY "${my_base_BINARY_DIR}/include")',
                '  message(FATAL_ERROR "my_base: ${my_base_POPULATED} ${my_base_SOURCE_DIR} ${my_base_BINARY_DIR}")',
                "endif()",
            ],
            # The short name and the namespaced one both exist.
            "ix-base IxBase::ix-base",
        )
        before = self.project_entries(proj)

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=202\n", msg=repr(ran))
        self.assertIn("Using ix-base v2, declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        self.assertEqual(ran.err.count("Configuring"), 2, msg=repr(ran))
        # Nothing is written into the project but compile_commands.json.
        self.assertEqual(self.project_entries(proj) - before, set())
        locked = _lock_entries(proj / ".mud" / "mud.lock")
        self.assertEqual(
            locked["ix-base"],
            {"name": "ix-base", "source": f"git+{url}?tag=v2#{v2}", "declared": "true"},
        )
        [entry] = self.entries("ix-base")
        self.assertIn(v2, entry.meta["source"])

        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        self.assertNothingTaken(again)

        # Kept by `mud clean`, like mud.lock, and used again without asking the remote.
        self.assertOk(self.mud("clean", cwd=proj))
        self.assertTrue((proj / ".mud" / "mud.lock").is_file())
        rebuilt = self.mud("run", cwd=proj)
        self.assertOk(rebuilt)
        self.assertEqual(rebuilt.out, "base=202\n", msg=repr(rebuilt))
        self.assertNothingTaken(rebuilt)

    def test_no_manifest_lockfile_can_be_committed_beside_the_cmake_file(self):
        url, v1, v2 = self.base_repo()
        self.registry({})
        proj = self.declaring_project(
            "decl-committed",
            [f"FetchContent_Declare(MyBase GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(MyBase)"],
            "IxBase::ix-base",
        )
        self.assertOk(self.mud("build", cwd=proj))
        pinned = (proj / ".mud" / "mud.lock").read_text(encoding="utf-8")

        # Committed where mud keeps it for itself: it moves to where a project brings one.
        self._git(proj, "init", "--quiet")
        self._git(proj, "add", "--force", ".mud/mud.lock")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertIn("Moving .mud/mud.lock", res.err)
        self.assertNotIn("Removing", res.err)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), pinned)
        self.assertFalse((proj / ".mud" / "mud.lock").exists())
        self._git(proj, "add", "--all")
        self._git(proj, "commit", "--quiet", "--message", "x")

        # A clone is pinned by it, also when the tag has moved.
        self._git(self.tmp, "clone", "--quiet", proj, "clone")
        self._git(self.tmp / "libs" / "ix-base", "tag", "--force", "v1", v2)
        ran = self.mud("run", cwd=self.tmp / "clone")
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertFalse((self.tmp / "clone" / ".mud" / "mud.lock").exists())

        # On a machine that never used the pin, the repository no longer says it is the tag's.
        env = self.env()
        env["MUD_HOME"] = str(self.tmp / "other-home")
        res = self.mud("build", cwd=self.tmp / "clone", env=env)
        self.assertExit(res, 2)
        self.assertIn(v1, self.assertErrorFormat(res, require_help=True)[0])
        self._git(self.tmp / "libs" / "ix-base", "tag", "--force", "v1", v1)
        self.assertOk(self.mud("build", cwd=self.tmp / "clone", env=env))

    def test_no_manifest_unknown_library_is_built_under_the_declared_name(self):
        url, _, _ = self.base_repo()
        self.registry({})
        proj = self.declaring_project(
            "decl-unknown",
            [f"FetchContent_Declare(MyBase GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(MyBase)"],
            "IxBase::ix-base",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("Using mybase v1, declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        self.assertEqual(len(self.entries("mybase")), 1)
        self.assertIn("mybase", _lock_entries(proj / ".mud" / "mud.lock"))

    def test_the_manifest_wins_over_the_declaration(self):
        url, v1, _ = self.base_repo()
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.declaring_project(
            "decl-manifest",
            [f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v2)",
             "FetchContent_MakeAvailable(my_base)"],
            "IxBase::ix-base",
        )
        (proj / "mud.toml").write_text(
            '[package]\nname = "decl-manifest"\nversion = "0.1.0"\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\n\n'
            '[dependencies]\nix-base = "1.2.0"\n',
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNothingTaken(ran)
        self.assertEqual(ran.err.count("Configuring"), 1, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertEqual(locked["ix-base"].get("version"), "1.2.0")
        self.assertNotIn("declared", locked["ix-base"])

    def test_an_override_wins_over_the_declaration(self):
        url, v1, v2 = self.base_repo()
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v2", "rev": v2, "find": ["IxBase"]}}
        )
        proj = self.declaring_project(
            "decl-override",
            [f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v2)",
             "FetchContent_MakeAvailable(my_base)"],
            "IxBase::ix-base",
        )
        (proj / "mud.toml").write_text(
            '[package]\nname = "decl-override"\nversion = "0.1.0"\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\n\n'
            f'[overrides]\nix-base = {{ git = "{url}", rev = "{v1}" }}\n',
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        # The index and the declaration both say v2 (202); the override's commit is v1.
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNotIn("nothing in the dependency graph uses it", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertNotIn("declared", locked["ix-base"])

    def test_a_branch_is_pinned_once_and_moves_only_on_update(self):
        url, _, v2 = self.base_repo()
        self.registry({})
        proj = self.declaring_project(
            "decl-branch",
            [f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG main)",
             "FetchContent_MakeAvailable(my_base)"],
            "IxBase::ix-base",
        )
        (proj / "mud.toml").write_text(
            '[package]\nname = "decl-branch"\nversion = "0.1.0"\n\n[cmake]\nroot = "CMakeLists.txt"\n',
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=202\n", msg=repr(ran))
        self.assertIn(f"Using my_base {v2[:10]}", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertEqual(locked["my_base"]["source"], f"git+{url}?branch=main#{v2}")
        self.assertEqual(locked["my_base"]["declared"], "true")
        self.assertFalse((proj / ".mud" / "mud.lock").exists())

        # The branch moves; the recorded commit is used until `mud update`.
        v3 = self.lib_commit(
            "ix-base",
            {"src/ix_base.cpp": '#include "ix_base.hpp"\nnamespace { int t = 303; }\n'
                                "int ix_base_value() { return t; }\nint* ix_base_instance_addr() { return &t; }\n"},
        )
        (proj / "CMakeLists.txt").write_text(
            (proj / "CMakeLists.txt").read_text(encoding="utf-8") + "# changed\n", encoding="utf-8"
        )
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, "base=202\n", msg=repr(again))
        self.assertEqual(again.err.count(" Configuring ") + again.err.count("Re-running CMake"), 1, msg=repr(again))

        # mud.lock is in step with mud.toml: removing nothing, keeping the declared entry.
        self.assertExit(self.mud("remove", "my_base", cwd=proj), 2)
        self.assertIn("my_base", _lock_entries(proj / "mud.lock"))

        updated = self.mud("update", cwd=proj)
        self.assertOk(updated)
        self.assertIn(f"Updating my_base {v2[:10]} -> {v3[:10]}", updated.err, msg=repr(updated))
        moved = self.mud("run", cwd=proj)
        self.assertOk(moved)
        self.assertEqual(moved.out, "base=303\n", msg=repr(moved))

    def test_a_removed_declaration_is_dropped_and_a_changed_one_pinned_again(self):
        url, _, _ = self.base_repo()
        self.registry({})
        proj = self.declaring_project(
            "decl-removed",
            [f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(my_base)"],
            "IxBase::ix-base",
        )
        self.assertOk(self.mud("build", cwd=proj))
        lock = proj / ".mud" / "mud.lock"
        self.assertIn("my_base", _lock_entries(lock))

        # Another tag: the entry built for v1 does not answer it.
        cmakelists = proj / "CMakeLists.txt"
        cmakelists.write_text(cmakelists.read_text(encoding="utf-8").replace("GIT_TAG v1", "GIT_TAG v2"),
                              encoding="utf-8")
        changed = self.mud("run", cwd=proj)
        self.assertOk(changed)
        self.assertEqual(changed.out, "base=202\n", msg=repr(changed))
        self.assertIn("Using my_base v2", changed.err, msg=repr(changed))
        self.assertIn("?tag=v2#", _lock_entries(lock)["my_base"]["source"])

        cmakelists.write_text(
            _cmake(
                "cmake_minimum_required(VERSION 3.24)",
                "project(decl_removed LANGUAGES CXX)",
                "add_executable(app main.cpp)",
            ),
            encoding="utf-8",
        )
        (proj / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse(lock.exists())

    def test_a_declaration_behind_a_find_package_the_store_answers_is_kept(self):
        url, v1, _ = self.base_repo()
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        fallback = [
            "find_package(IxBase QUIET)",
            "if(NOT IxBase_FOUND)",
            f"  FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v1)",
            "  FetchContent_MakeAvailable(my_base)",
            "endif()",
        ]
        proj = self.declaring_project("decl-fallback", fallback, "IxBase::ix-base")
        self.assertOk(self.mud("build", cwd=proj))
        lock = proj / ".mud" / "mud.lock"
        self.assertIn("ix-base", _lock_entries(lock))

        # Once built, the store answers the find_package and the FetchContent call is not reached:
        # the declaration still stands.
        cmakelists = proj / "CMakeLists.txt"
        cmakelists.write_text(cmakelists.read_text(encoding="utf-8") + "# touched\n", encoding="utf-8")
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, "base=101\n", msg=repr(again))
        self.assertIn("Re-running CMake", again.err, msg=repr(again))
        self.assertNothingTaken(again)
        self.assertIn("ix-base", _lock_entries(lock))

        # Without the declaration the find_package alone does not keep it.
        text = cmakelists.read_text(encoding="utf-8")
        for line in fallback[1:]:
            text = text.replace(line + "\n", "")
        cmakelists.write_text(text.replace("IxBase::ix-base", ""), encoding="utf-8")
        (proj / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse(lock.exists())

    def test_a_declaration_with_a_patch_is_built_with_the_project_and_patched(self):
        # userver declares Boost with a patch to its CMake file, which does not build without it.
        url, v1, _ = self.base_repo()
        self.registry({})
        source = self.tmp / "libs" / "ix-base"
        cmake = (source / "CMakeLists.txt").read_text(encoding="utf-8")
        self.lib_commit("ix-base", {"CMakeLists.txt":
                                    cmake + 'message(FATAL_ERROR "this source needs fix.patch")\n'})
        self._git(source, "tag", "v3")
        head = cmake.splitlines()[:3]
        self.assertEqual(head[0], "cmake_minimum_required(VERSION 3.16)")
        # The line ends of the file, as lib_commit wrote it on this system.
        body = (f"-{head[0]}", "+cmake_minimum_required(VERSION 3.21)", f" {head[1]}", f" {head[2]}")
        good = ("--- a/CMakeLists.txt\n+++ b/CMakeLists.txt\n@@ -1,3 +1,3 @@\n"
                + "".join(line + os.linesep for line in body))
        # It writes into a file that git left alone, too.
        script = ('file(APPEND src/ix_base.cpp "// ${WHAT}\\n")\nfile(READ CMakeLists.txt text)\nstring(REGEX REPLACE "message.FATAL_ERROR[^\\n]*" "" '
                  'text "${text}")\nfile(WRITE CMakeLists.txt "${text}\\nset(PATCHED ${WHAT})\\n")\n')
        for minimum in ("3.24", "3.30"):  # a build of its own for the command, or this configure
            with self.subTest(minimum):
                # The project is in a repository, as projects are, and one step wants one in the copy.
                proj = self.declaring_project(
                    "decl-patched-" + minimum.replace(".", "-"),
                    [
                        f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v3",
                        "  PATCH_COMMAND git reset -q --hard",
                        "  COMMAND git apply ${CMAKE_CURRENT_SOURCE_DIR}/fix.patch",
                        "  COMMAND ${CMAKE_COMMAND} -DWHAT=${WHAT} -P ${CMAKE_CURRENT_SOURCE_DIR}/fix.cmake)",
                        "FetchContent_MakeAvailable(my_base)",
                        'file(READ "${my_base_SOURCE_DIR}/CMakeLists.txt" text)',
                        'string(REGEX MATCH "VERSION 3...|PATCHED [a-z0-9]+" first "${text}")',
                        'string(REGEX MATCH "PATCHED [a-z0-9]+" last "${text}")',
                        'message(STATUS "SEEN ${first} ${last}")',
                    ],
                    "IxBase::ix-base",
                    extra=(),
                )
                text = (proj / "CMakeLists.txt").read_text(encoding="utf-8")
                first = text.splitlines()[0]
                (proj / "CMakeLists.txt").write_text(
                    text.replace(first, f"cmake_minimum_required(VERSION {minimum})\nset(WHAT one)", 1),
                    encoding="utf-8")
                (proj / "fix.patch").write_bytes(good.encode())
                (proj / "fix.cmake").write_text(script, encoding="utf-8")
                self._git(proj, "init", "-q")
                self.isolate(proj)
                ran = self.mud("run", "-v", cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out.splitlines()[-1], "base=202", msg=repr(ran))
                self.assertIn("in the project's build (its declaration patches it: fix.patch)", ran.err)
                self.assertIn("SEEN VERSION 3.21 PATCHED one", ran.out + ran.err, msg=repr(ran))
                again = self.mud("run", cwd=proj)
                self.assertOk(again)
                self.assertNotIn("Configuring", again.err)
                # Patched anew when the patch changes.
                (proj / "fix.patch").write_bytes(good.replace("3.21", "3.22").encode())
                ran = self.mud("run", "-v", cwd=proj)
                self.assertOk(ran)
                self.assertIn("SEEN VERSION 3.22 PATCHED one", ran.out + ran.err, msg=repr(ran))
                # One that does not apply stops the build.
                (proj / "fix.patch").write_bytes(good.replace("3.16", "3.15").encode())
                failed = self.mud("build", cwd=proj)
                self.assertExit(failed, 1)
                self.assertIn("patch does not apply", failed.err)

    def test_declarations_of_earlier_configures_are_still_answered(self):
        # userver declares its libraries through CPM.cmake, so no FetchContent_Declare in its
        # files spells a source out, and some only once an earlier one is there. Every
        # declaration a build took is answered at its later configures, not only the newest.
        base_url, _, _ = self.base_repo()
        alpha_url, _ = self.lib_repo("alpha")
        self.registry({})
        main = (
            "#include <cstdio>\n"
            '#include "ix_base.hpp"\n'
            "#include <alpha/alpha.h>\n"
            'int main() { std::printf("%d %d\\n", ix_base_value(), alpha_value()); }\n'
        )
        proj = self.declaring_project(
            "decl-rounds",
            [
                f'set(base_where "{base_url}")',
                "FetchContent_Declare(my_base GIT_REPOSITORY ${base_where} GIT_TAG v1)",
                "FetchContent_MakeAvailable(my_base)",
                'if(EXISTS "${my_base_SOURCE_DIR}/IX_BASE_SOURCE_MARKER.txt")',
                f'  set(alpha_where "{alpha_url}")',
                "  FetchContent_Declare(alpha GIT_REPOSITORY ${alpha_where} GIT_TAG v1)",
                "  FetchContent_MakeAvailable(alpha)",
                "endif()",
            ],
            "IxBase::ix-base alpha::alpha",
            main=main,
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "101 11\n", msg=repr(ran))
        self.assertEqual(ran.err.count("Configuring"), 3, msg=repr(ran))
        # From the lockfile, in a build folder started afresh.
        self.assertOk(self.mud("clean", cwd=proj))
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, "101 11\n", msg=repr(again))

    def test_a_rejecting_find_module_then_a_cpm_style_declaration(self):
        # userver: its own Findre2, answered from the store, has find_package_handle_standard_args
        # set re2_FOUND and RE2_FOUND, then turns re2_FOUND off for the version; CMake leaves it
        # off, and userver goes on to CPM.cmake, which writes re2-config.cmake into the redirects
        # folder before it fetches. The project must see re2_FOUND off, and the declaration must
        # still give the store's targets.
        url, v1, _ = self.base_repo()
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.declaring_project(
            "decl-rejecting",
            [
                'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")',
                "find_package(IxBase QUIET)",
                "if(IxBase_FOUND)",
                '  message(FATAL_ERROR "IxBase_FOUND is on after the module turned it off")',
                "endif()",
                'file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/ixbase-config.cmake" "# CPM\\n")',
                f"FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v1)",
                "FetchContent_MakeAvailable(my_base)",
            ],
            "IxBase::ix-base",
        )
        (proj / "cmake").mkdir()
        (proj / "cmake" / "FindIxBase.cmake").write_text(
            "set(IxBase_FOUND TRUE)\nset(IXBASE_FOUND TRUE)\n"
            "# Too old for this project.\nset(IxBase_FOUND OFF)\n",
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))

    def test_two_declarations_are_built_after_one_configure(self):
        base_url, _, _ = self.base_repo()
        alpha_url, alpha_sha = self.lib_archive("alpha")
        self.registry({})
        proj = self.declaring_project(
            "decl-two",
            [
                f"FetchContent_Declare(my_base GIT_REPOSITORY {base_url} GIT_TAG v1)",
                f"FetchContent_Declare(alpha URL {alpha_url})",
                "FetchContent_MakeAvailable(my_base alpha)",
            ],
            "IxBase::ix-base alpha::alpha",
            main=(
                "#include <cstdio>\n"
                '#include "ix_base.hpp"\n'
                "#include <alpha/alpha.h>\n"
                'int main() { std::printf("%d %d\\n", ix_base_value(), alpha_value()); }\n'
            ),
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "101 11\n", msg=repr(ran))
        self.assertEqual(ran.err.count("Configuring"), 2, msg=repr(ran))
        self.assertIn("Using my_base v1, declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        self.assertIn("Using alpha, declared at CMakeLists.txt:5", ran.err, msg=repr(ran))
        # An archive declared without a hash is pinned by the hash of what was downloaded.
        locked = _lock_entries(proj / ".mud" / "mud.lock")
        self.assertEqual(locked["alpha"]["source"], f"url+{alpha_url}#sha256={alpha_sha}")

    def test_an_archive_declared_with_another_hash_algorithm_is_checked_and_built(self):
        alpha_url, alpha_sha = self.lib_archive("alpha")
        data = (self.tmp / "archives" / "alpha.tar.gz").read_bytes()
        self.registry({})
        alpha_main = (
            "#include <cstdio>\n"
            "#include <alpha/alpha.h>\n"
            'int main() { std::printf("%d\\n", alpha_value()); }\n'
        )
        for algorithm in ("MD5", "SHA3_256"):
            digest = hashlib.new(algorithm.lower(), data).hexdigest()
            proj = self.declaring_project(
                f"decl-{algorithm.lower()}",
                [
                    f"FetchContent_Declare(alpha URL {alpha_url} URL_HASH {algorithm}={digest})",
                    "FetchContent_MakeAvailable(alpha)",
                ],
                "alpha::alpha",
                main=alpha_main,
            )
            ran = self.mud("run", cwd=proj)
            self.assertOk(ran)
            self.assertEqual(ran.out, "11\n", msg=repr(ran))
            locked = _lock_entries(proj / ".mud" / "mud.lock")["alpha"]
            self.assertEqual(locked["source"], f"url+{alpha_url}#sha256={alpha_sha}")
            self.assertEqual(locked["url-hash"], f"{algorithm.lower()}={digest}")
            again = self.mud("run", cwd=proj)
            self.assertOk(again)
            self.assertEqual(again.out, "11\n", msg=repr(again))

        # A hash the archive does not have stops the build, and one CMake cannot check too.
        for declared, message in (
            ("MD5=" + "0" * 32, "does not have the MD5 its URL_HASH gives"),
            ("SHA2=" + "0" * 64, "is not a hash CMake can check"),
        ):
            proj = self.declaring_project(
                f"decl-wrong-{declared.split('=')[0].lower()}",
                [
                    f"FetchContent_Declare(alpha URL {alpha_url} URL_HASH {declared})",
                    "FetchContent_MakeAvailable(alpha)",
                ],
                "alpha::alpha",
                main=alpha_main,
            )
            failed = self.mud("build", cwd=proj)
            self.assertNotEqual(failed.code, 0, msg=repr(failed))
            self.assertIn(message, failed.err, msg=repr(failed))
            self.assertFalse((proj / ".mud" / "mud.lock").exists())

    def test_an_archive_and_a_folder_of_the_project_are_taken_by_their_path(self):
        self.registry({})
        third_party = "${CMAKE_SOURCE_DIR}/third_party"
        proj = self.declaring_project(
            "decl-local",
            [
                f"FetchContent_Declare(alpha URL {third_party}/alpha.tar.gz)",
                "FetchContent_Declare(ix_base URL ${CMAKE_SOURCE_DIR}/third_party/ix-base)",
                "FetchContent_MakeAvailable(alpha ix_base)",
            ],
            "alpha::alpha ix-base",
            main=(
                "#include <cstdio>\n"
                "#include <alpha/alpha.h>\n"
                '#include "ix_base.hpp"\n'
                'int main() { std::printf("%d %d\\n", alpha_value(), ix_base_value()); }\n'
            ),
        )
        _, sha256 = self.lib_archive("alpha")
        (proj / "third_party").mkdir()
        shutil.copy(self.tmp / "archives" / "alpha.tar.gz", proj / "third_party")
        self._copy_lib("ix-base", proj / "third_party" / "ix-base")
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "11 101\n", msg=repr(ran))
        self.assertIn(
            "Using ix_base (third_party/ix-base), declared at CMakeLists.txt:5", ran.err
        )
        # The archive is built into the store and pinned, the folder with the project.
        self.assertEqual(len(self.entries("alpha")), 1)
        self.assertEqual(self.entries("ix_base"), [])
        locked = _lock_entries(proj / "mud.lock")
        self.assertRegex(locked["alpha"]["source"], rf"third_party/alpha\.tar\.gz#sha256={sha256}$")
        self.assertEqual(locked["ix_base"]["source"], "path+third_party/ix-base")
        self.assertEqual(locked["ix_base"]["in-tree"], "true")

        self.assertNotIn("outside this project's repository", ran.err)

        # An edit in the folder is built, as one of the project's own files, with no configure.
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        source = proj / "third_party" / "ix-base" / "src" / "ix_base.cpp"
        if sys.platform == "win32":
            # Object files carry the second they were made in, and MSVC's incremental link goes
            # by it: one made again within that second, at the same size, is linked as it was.
            time.sleep(1.1)
        source.write_text(source.read_text(encoding="utf-8").replace("101", "7"), encoding="utf-8")
        edited = self.mud("run", cwd=proj)
        self.assertOk(edited)
        self.assertEqual(edited.out, "11 7\n", msg=repr(edited))
        self.assertNotIn("Configuring", edited.err, msg=repr(edited))
        # The lockfile's entries stand when the project is configured afresh.
        text = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertOk(self.mud("clean", cwd=proj))
        rebuilt = self.mud("run", cwd=proj)
        self.assertOk(rebuilt)
        self.assertEqual(rebuilt.out, "11 7\n", msg=repr(rebuilt))
        self.assertNothingTaken(rebuilt)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), text)

        # A folder elsewhere is one only this machine has.
        (proj / "third_party" / "ix-base").rename(self.tmp / "ix-base")
        cmake = proj / "CMakeLists.txt"
        declared = cmake.read_text(encoding="utf-8")
        cmake.write_text(declared.replace("third_party/ix-base", "../ix-base"), encoding="utf-8")
        elsewhere = self.mud("run", cwd=proj)
        self.assertOk(elsewhere)
        self.assertEqual(elsewhere.out, "11 7\n", msg=repr(elsewhere))
        self.assertIn("outside this project's repository", elsewhere.err)

        # An open build keeps the store for the archive.
        (proj / "mud.toml").unlink()
        (proj / "mud.lock").unlink()
        self.assertOk(self.mud("clean", cwd=proj))
        opened = self.mud("run", cwd=proj)
        self.assertOk(opened)
        self.assertEqual(opened.out, "11 7\n", msg=repr(opened))
        self.assertNotIn("Using FetchContent for the libraries", opened.err, msg=repr(opened))

    def test_find_package_of_an_undeclared_name_is_still_an_error(self):
        url, v1 = self.lib_repo("ix-base")
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.make_project(
            "decl-find",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(decl_find LANGUAGES CXX)",
                    "find_package(IxBase REQUIRED)",
                ),
            },
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`IxBase`", message, msg=repr(failed))
        self.assertIn("mud add ix-base", help_line, msg=repr(failed))
        self.assertFalse((proj / ".mud" / "mud.lock").exists())


# A project that compiles be-sources' files itself, as Box2D's samples compile implot and imgui
# and textadept compiles lua: FetchContent only fetched them, as none has a CMakeLists.txt.
class FetchContentInTree(DeclaredTestCase):
    """A declared library the store's copy cannot stand in for is built in the project's tree,
    as FetchContent builds it, from the source mud pinned (wrapped.md, "FetchContent
    declarations")."""

    def project(self, name, lines, links, main):
        return self.make_project(
            name,
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    f"project({name.replace('-', '_')} LANGUAGES C CXX)",
                    "include(FetchContent)",
                    *lines,
                    "add_executable(app main.cpp)",
                    f"target_link_libraries(app PRIVATE {links})",
                ),
                "main.cpp": main,
            },
        )

    def assertInTree(self, proj, package, ran, why):
        self.assertIn(f"in the project's build ({why})", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / ".mud" / "mud.lock")
        self.assertEqual(locked[package].get("in-tree"), "true", msg=repr(locked))
        self.assertEqual(locked[package].get("declared"), "true", msg=repr(locked))
        tree = self.mud("tree", cwd=proj)
        self.assertOk(tree)
        self.assertIn(f"{package}", tree.out, msg=repr(tree))
        self.assertIn("(FetchContent, built with the project)", tree.out, msg=repr(tree))
        self.assertEqual(tree.err, "")
        self.assertNotIn("(not built)", tree.out, msg=repr(tree))
        self.assertRunsAgain(proj, ran.out)
        # The decision stands: after `mud clean` nothing is tried in the store again.
        self.assertOk(self.mud("clean", cwd=proj))
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, ran.out, msg=repr(again))
        self.assertNothingTaken(again)
        self.assertEqual(again.err.count("Configuring"), 1, msg=repr(again))
        return again

    def test_a_library_that_builds_a_shared_library_is_built_in_the_projects_tree(self):
        # wasm3 declares uvwasi, which builds a static and a shared library; the store holds
        # static libraries only.
        url, _ = self.lib_repo("basic-shared")
        self.registry({})
        proj = self.project(
            "decl-shared",
            [
                # So that the DLL is found beside the program on Windows, and has an import
                # library: the fixture marks nothing for export. A variable of the project
                # reaches a library built with it.
                'set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")',
                "set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)",
                f"FetchContent_Declare(basicshared GIT_REPOSITORY {url} GIT_TAG v1)",
                "FetchContent_MakeAvailable(basicshared)",
            ],
            "basic-shared",
            '#include <cstdio>\n#include "basic_shared.hpp"\n'
            'int main() { std::printf("shared=%d\\n", basic_shared_value()); }\n',
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "shared=33\n", msg=repr(ran))
        self.assertIn("Using basicshared v1, declared at CMakeLists.txt:6", ran.err, msg=repr(ran))
        self.assertInTree(proj, "basicshared", ran, "it installs a shared library")
        self.assertEqual(self.entries("basicshared"), [])

    def test_a_library_without_install_rules_is_built_in_the_projects_tree(self):
        url, _ = self.lib_repo("ix-no-install")
        self.registry({})
        proj = self.project(
            "decl-no-install",
            [f"FetchContent_Declare(noinst GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(noinst)"],
            "ix-no-install",
            '#include <cstdio>\n#include "ix_no_install.hpp"\n'
            'int main() { std::printf("%d\\n", ix_no_install_value()); }\n',
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "910\n", msg=repr(ran))
        self.assertInTree(proj, "noinst", ran, "it installs nothing")

    def test_a_library_built_with_the_project_has_its_submodules_and_populates(self):
        # Its CMake is the project's: what it populates is found and handed over too, though its
        # files are not in the project. Its submodules are those the declaration asks for.
        payload, sha256 = self.lib_archive("be-sources")
        lib = self.tmp / "libs" / "withsubs"
        subs = {}
        for name in ("wanted", "unwanted"):
            repo = self.make_project(Path("libs") / name, {f"{name}.h": "#define SUB_VALUE 7\n"})
            self._git(repo, "init", "--quiet")
            self._git(repo, "add", "--all")
            self._git(repo, "commit", "--quiet", "--message", name)
            subs[name] = repo.as_uri()
        self.make_project(
            Path("libs") / "withsubs",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(withsubs C)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(pp URL {payload} URL_HASH SHA256={sha256})",
                    "FetchContent_Populate(pp)",
                    'if(NOT EXISTS "${pp_SOURCE_DIR}/include/be_sources/answer.h")',
                    '  message(FATAL_ERROR "pp was not populated")',
                    "endif()",
                    'if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ext/unwanted/unwanted.h")',
                    '  message(FATAL_ERROR "a submodule nothing asked for")',
                    "endif()",
                    "add_library(withsubs STATIC withsubs.c)",
                    "target_include_directories(withsubs PRIVATE ext/wanted)",
                ),
                "withsubs.c": '#include "wanted.h"\nint withsubs(void) { return SUB_VALUE; }\n',
            },
        )
        self._git(lib, "init", "--quiet")
        for name, url in subs.items():
            self._git(lib, "-c", "protocol.file.allow=always", "submodule", "add", "--quiet", url,
                      f"ext/{name}")
        self._git(lib, "add", "--all")
        self._git(lib, "commit", "--quiet", "--message", "lib")
        self._git(lib, "tag", "v1")
        self.registry({})
        proj = self.project(
            "decl-subs",
            [
                f"FetchContent_Declare(withsubs GIT_REPOSITORY {lib.as_uri()} GIT_TAG v1",
                "  GIT_SUBMODULES ext/wanted GIT_SHALLOW ON)",
                "FetchContent_MakeAvailable(withsubs)",
            ],
            "withsubs",
            '#include <cstdio>\nextern "C" int withsubs(void);\n'
            'int main() { std::printf("%d\\n", withsubs()); }\n',
        )
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "7\n", msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertEqual(locked["withsubs"].get("in-tree"), "true", msg=repr(locked))
        self.assertEqual(locked["decl-subs-pp"].get("populate"), "pp", msg=repr(locked))
        self.assertNotIn("in-tree", locked["decl-subs-pp"], msg=repr(locked))

    def test_a_target_changed_after_the_first_build_is_seen_when_ninja_configures(self):
        url, _ = self.lib_repo("ix-base")
        self.registry({})
        proj = self.project(
            "decl-later",
            [f"FetchContent_Declare(ixbase GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(ixbase)"],
            "IxBase::ix-base",
            BASE_MAIN,
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(len(self.entries("ixbase")), 1)
        lists = proj / "CMakeLists.txt"
        lists.write_text(
            lists.read_text(encoding="utf-8")
            + "target_compile_definitions(ix-base PRIVATE IX_FROM_PROJECT)\n",
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("in the project's build (CMakeLists.txt:8 changes its target `ix-base`)",
                      ran.err, msg=repr(ran))

    def test_a_library_that_needs_the_projects_settings_is_built_in_its_tree(self):
        # flameshot's qhotkey looks up Qt 5 unless the project chose Qt 6 before the call, which
        # a build in the store never sees.
        url, _ = self.lib_repo("ix-base")
        original = (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit(
            "ix-base",
            {
                "CMakeLists.txt": original.replace(
                    "include(GNUInstallDirs)\n",
                    "if(NOT IX_MODERN)\n  find_package(IxAncient REQUIRED)\nendif()\n"
                    "include(GNUInstallDirs)\n",
                    1,
                )
            },
        )
        self.registry({})
        proj = self.project(
            "decl-settings",
            [
                f"FetchContent_Declare(ixbase GIT_REPOSITORY {url} GIT_TAG {rev})",
                "set(IX_MODERN ON)",
                "FetchContent_MakeAvailable(ixbase)",
            ],
            "IxBase::ix-base",
            BASE_MAIN,
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertInTree(
            proj, "ixbase", ran,
            "mud cannot build it on its own: it requires the CMake package `IxAncient`",
        )

    def test_a_project_that_changes_a_declared_target_gets_it_built_in_its_tree(self):
        # rhubarb sets PRIVATE compile options on googletest's targets, and spdlog on fmt's;
        # imported targets take none. As a subdirectory the library also sees the project's
        # variables, which a store build never does.
        url, _ = self.lib_repo("ix-base")
        rev = self.lib_commit(
            "ix-base",
            {
                "src/ix_base.cpp": (
                    '#include "ix_base.hpp"\n'
                    "#if defined(IX_FROM_PROJECT) && defined(IX_OPTION_SEEN)\n"
                    "int ix_base_value() { return 303; }\n"
                    "#else\n"
                    "int ix_base_value() { return 101; }\n"
                    "#endif\n"
                    "int* ix_base_instance_addr() { static int x; return &x; }\n"
                ),
                "CMakeLists.txt": (
                    (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
                    + "if(IX_PROJECT_OPTION)\n"
                    "  target_compile_definitions(ix-base PRIVATE IX_OPTION_SEEN)\n"
                    "endif()\n"
                ),
            },
        )
        self.registry({})
        proj = self.project(
            "decl-private",
            [
                f"FetchContent_Declare(ixbase GIT_REPOSITORY {url} GIT_TAG {rev})",
                "set(IX_PROJECT_OPTION ON)",
                "FetchContent_MakeAvailable(ixbase)",
                "target_compile_definitions(ix-base PRIVATE IX_FROM_PROJECT)",
            ],
            "IxBase::ix-base",
            BASE_MAIN,
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=303\n", msg=repr(ran))
        # Built once in the store, which the project's configure then showed could not stand in.
        self.assertIn("Using ixbase " + rev[:10] + ", declared at CMakeLists.txt:4", ran.err,
                      msg=repr(ran))
        self.assertInTree(proj, "ixbase", ran, "CMakeLists.txt:7 changes its target `ix-base`")


    # The index says how mimalloc is built, with its shared library off; Serial Studio declares
    # mimalloc, switches the shared library on, and links and sets options on its target. With
    # the index's settings there is no such target.
    def shared_by_choice(self, name, uses):
        url, _ = self.lib_repo("ix-base")
        rev = self.lib_commit(
            "ix-base",
            {
                "CMakeLists.txt": (
                    (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
                    + "option(IX_SHARED_TOO \"The shared library\" ON)\n"
                    "if(IX_SHARED_TOO)\n"
                    "  add_library(ix-shared SHARED src/ix_base.cpp)\n"
                    "  target_include_directories(ix-shared PUBLIC\n"
                    "    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)\n"
                    "endif()\n"
                ),
            },
        )
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0", "git": url, "tag": "v1", "rev": rev, "find": ["IxBase"],
                    "options": {"IX_SHARED_TOO": False},
                }
            }
        )
        return self.project(
            name,
            [
                'set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")',
                "set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)",
                f"FetchContent_Declare(ixbase GIT_REPOSITORY {url} GIT_TAG {rev})",
                "FetchContent_MakeAvailable(ixbase)",
                *uses,
            ],
            "ix-shared",
            BASE_MAIN,
        )

    def test_a_target_only_the_projects_settings_make_is_built_in_its_tree(self):
        proj = self.shared_by_choice(
            "decl-absent",
            ["target_compile_definitions(ix-shared PRIVATE IX_FROM_PROJECT)", "enable_testing()",
             "add_test(NAME app COMMAND $<TARGET_NAME:app>)"],
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertInTree(
            proj, "ix-base", ran,
            "CMakeLists.txt:8 uses its target `ix-shared`, which it has only with the project's "
            "settings",
        )
        # And its tests run, where the shared library must be found.
        self.assertOk(self.mud("test", cwd=proj))

    def test_a_target_that_is_only_linked_and_only_the_projects_settings_make(self):
        # CMake hands a plain name that is no target to the linker.
        proj = self.shared_by_choice("decl-absent-link", [])
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("the project links its target `ix-shared`", ran.err, msg=repr(ran))

    def test_what_cpm_adds_in_one_folder_is_linked_in_another(self):
        # NotepadNext: CPM.cmake looks a package up first, as mud asks it to, and what it finds is
        # seen in its folder only; what it declares, everywhere, by its short name too.
        url, rev = self.lib_repo("ix-base")
        proj = self.make_project(
            "decl-cpm",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)", "project(decl_cpm CXX)",
                    "add_subdirectory(third)", "add_subdirectory(src)",
                ),
                "third/CMakeLists.txt": _cmake(
                    "include(FetchContent)",
                    "function(CPMAddPackage)",
                    '  cmake_parse_arguments(CPM_ARGS "" "NAME;URL;TAG" "" ${ARGN})',
                    "  if(CPM_USE_LOCAL_PACKAGES)",
                    "    find_package(${CPM_ARGS_NAME} QUIET)",
                    "    if(${CPM_ARGS_NAME}_FOUND)",
                    "      return()",
                    "    endif()",
                    "  endif()",
                    "  FetchContent_Declare(${CPM_ARGS_NAME} GIT_REPOSITORY ${CPM_ARGS_URL} "
                    "GIT_TAG ${CPM_ARGS_TAG})",
                    "  FetchContent_MakeAvailable(${CPM_ARGS_NAME})",
                    "endfunction()",
                    f"CPMAddPackage(NAME IxBase URL {url} TAG {rev})",
                ),
                "src/CMakeLists.txt": _cmake(
                    "add_executable(app main.cpp)", "target_link_libraries(app PRIVATE ix-base)"
                ),
                "src/main.cpp": BASE_MAIN,
            },
        )
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNotIn("in the project's build", ran.err)

    def test_a_header_installed_in_another_folder_than_the_build_has_it_in(self):
        # NotepadNext's QSimpleUpdater.
        folder = self.make_project(
            "libs/qsu",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(qsu CXX)\n"
                "add_library(qsu STATIC qsu.cpp)\ntarget_include_directories(qsu PUBLIC\n"
                "  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)\n"
                "install(TARGETS qsu EXPORT qsuTargets ARCHIVE DESTINATION lib)\n"
                "install(FILES include/qsu.h DESTINATION include/qsu)\n"
                "install(EXPORT qsuTargets FILE qsuConfig.cmake DESTINATION lib/cmake/qsu)\n",
                "include/qsu.h": "int qsu();\n",
                "qsu.cpp": '#include "qsu.h"\nint qsu() { return 6; }\n',
            },
        )
        self._git(folder, "init", "--quiet")
        self._git(folder, "add", "--all")
        self._git(folder, "commit", "--quiet", "--message", "qsu")
        rev = self._git(folder, "rev-parse", "HEAD")
        main = '#include <cstdio>\n#include "%s"\nint main() { std::printf("qsu=%%d\\n", qsu()); }\n'
        lines = [f"FetchContent_Declare(qsu GIT_REPOSITORY {folder.as_uri()} GIT_TAG {rev})",
                 "FetchContent_MakeAvailable(qsu)"]
        proj = self.project("decl-moved", lines, "qsu", main % "qsu.h")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "qsu=6\n", msg=repr(ran))
        self.assertInTree(
            proj, "qsu", ran, "it installs `qsu.h` in another folder than its own build has it in"
        )
        # A header that is nowhere is the project's to put right.
        proj = self.project("decl-not-moved", lines, "qsu", main % "qsu/not.h")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertNotIn("in the project's build", failed.err)

    def test_an_absent_target_first_used_after_a_build_is_seen_when_ninja_configures(self):
        proj = self.shared_by_choice("decl-absent-later", [])
        lists = proj / "CMakeLists.txt"
        text = lists.read_text(encoding="utf-8")
        lists.write_text(text.replace("PRIVATE ix-shared", "PRIVATE IxBase::ix-base"),
                         encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
        lists.write_text(text + "add_dependencies(app ix-shared)\n", encoding="utf-8")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("uses its target `ix-shared`", ran.err, msg=repr(ran))


def _compiles_be_sources(name):
    return [
        f'if(NOT {name}_POPULATED OR NOT IS_DIRECTORY "${{{name}_BINARY_DIR}}")',
        f'  message(FATAL_ERROR "{name}: ${{{name}_POPULATED}} ${{{name}_BINARY_DIR}}")',
        "endif()",
        "if(APPLE)",
        "  set(be_os macos)",
        "elseif(WIN32)",
        "  set(be_os windows)",
        "else()",
        "  set(be_os linux)",
        "endif()",
        f"add_library({name} STATIC ${{{name}_SOURCE_DIR}}/src/answer.c",
        f"  ${{{name}_SOURCE_DIR}}/platform/${{be_os}}.c)",
        f"target_include_directories({name} PUBLIC ${{{name}_SOURCE_DIR}}/include",
        f"  PRIVATE ${{{name}_SOURCE_DIR}}/src)",
        f"target_compile_definitions({name} PUBLIC BE_SOURCES_BASE=40)",
    ]


SOURCES_MAIN = (
    "#include <cstdio>\n"
    '#include "be_sources/answer.h"\n'
    'int main() { std::printf("answer=%d %s\\n", be_sources_answer(), be_sources_os()); }\n'
)


class FetchContentSourceOnly(DeclaredTestCase):
    """A declared library with no CMake build of its own is fetched, pinned and populated, and
    the project compiles its files (wrapped.md, "FetchContent declarations")."""

    def project_compiling(self, label, name, declaration):
        return self.make_project(
            label,
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    f"project({label.replace('-', '_')} LANGUAGES C CXX)",
                    "include(FetchContent)",
                    declaration,
                    f"FetchContent_MakeAvailable({name})",
                    *_compiles_be_sources(name),
                    "add_executable(app main.cpp)",
                    f"target_link_libraries(app PRIVATE {name})",
                ),
                "main.cpp": SOURCES_MAIN,
            },
        )

    def assertBuiltByTheProject(self, proj, package, source):
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, f"answer=42 {mudtest_os()}\n", msg=repr(ran))
        self.assertIn(f"Using {package}", ran.err, msg=repr(ran))
        self.assertIn("declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        # Fetched and pinned, never built into the store.
        self.assertEqual(self.entries(package), [])
        locked = _lock_entries(proj / ".mud" / "mud.lock")
        self.assertEqual(locked[package]["declared"], "true")
        self.assertIn(source, locked[package]["source"])
        # Nothing changed: nothing configured, and the pin stands.
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        self.assertIn(package, _lock_entries(proj / ".mud" / "mud.lock"))
        return ran

    def test_a_library_without_a_cmakelists_is_fetched_for_the_project_to_compile(self):
        # Box2D's samples declare implot, which has no CMakeLists.txt.
        url, rev = self.lib_repo("be-sources")
        self.registry({})
        proj = self.project_compiling(
            "decl-implot", "implot", f"FetchContent_Declare(implot GIT_REPOSITORY {url} GIT_TAG v1)"
        )
        self.assertBuiltByTheProject(proj, "implot", rev)

    def test_an_index_library_built_from_a_recipe_is_only_fetched_when_declared(self):
        # Box2D's samples declare imgui by its repository and compile it as `imgui` themselves:
        # FetchContent gives no targets for a library without a CMakeLists.txt, so neither does mud.
        url, rev = self.lib_repo("be-sources")
        self.registry(
            {"bes": {"version": "1.2.0", "git": url, "rev": rev, "build": "sources",
                     "sources": {"files": ["src/*.c"], "include": ["include"]}}}
        )
        proj = self.project_compiling(
            "decl-imgui", "bes", f"FetchContent_Declare(bes GIT_REPOSITORY {url} GIT_TAG v1)"
        )
        self.assertBuiltByTheProject(proj, "bes", rev)

    def test_an_archive_of_a_recipe_library_declared_with_sha512_is_fetched_once(self):
        # userver declares OpenSSL's release archive with a SHA512 URL_HASH; the index builds
        # OpenSSL from a `commands` recipe, so the declaration is only fetched.
        url, sha = self.lib_archive("be-sources")
        data = (self.tmp / "archives" / "be-sources.tar.gz").read_bytes()
        digest = hashlib.sha512(data).hexdigest()
        self.registry(
            {"bes": {"version": "1.2.0", "url": url, "sha256": sha, "build": "sources",
                     "sources": {"files": ["src/*.c"], "include": ["include"]}}}
        )
        proj = self.project_compiling(
            "decl-sha512", "bes",
            f"FetchContent_Declare(bes URL {url} URL_HASH SHA512={digest.upper()})",
        )
        self.assertBuiltByTheProject(proj, "bes", sha)
        (proj / "CMakeLists.txt").write_text(
            (proj / "CMakeLists.txt").read_text(encoding="utf-8") + "# touched\n", encoding="utf-8")
        again = self.mud("run", cwd=proj)
        self.assertOk(again)

    def test_a_nuget_package_is_unpacked_as_the_zip_archive_it_is(self):
        # webview declares the WebView2 SDK by NuGet's URL, which names no file: a .nupkg is a
        # zip archive, its files at the top.
        staged = self.tmp / "archives" / "staged"
        self._copy_lib("be-sources", staged)
        package = self.tmp / "archives" / "package" / "Be.Sources" / "1.2.0"
        package.parent.mkdir(parents=True)
        with zipfile.ZipFile(package, "w") as archive:
            for path in sorted(staged.rglob("*")):
                if path.is_file():
                    archive.write(path, path.relative_to(staged).as_posix())
        archive_sha = hashlib.sha256(package.read_bytes()).hexdigest()
        self.registry({})
        proj = self.project_compiling(
            "decl-nupkg", "bes", f"FetchContent_Declare(bes URL {package.as_uri()})"
        )
        self.assertBuiltByTheProject(proj, "bes", archive_sha)

    def test_an_index_library_built_on_other_systems_only_is_still_fetched(self):
        # textadept compiles libtermkey's files itself on Windows, where the index builds none.
        url, rev = self.lib_repo("be-sources")
        elsewhere = [system for system in ("linux", "macos", "windows") if system != mudtest_os()]
        self.registry(
            {"bes": {"version": "1.2.0", "git": url, "rev": rev, "build": "sources",
                     "sources": {"files": ["src/*.c"], "include": ["include"]},
                     "systems": elsewhere}}
        )
        proj = self.project_compiling(
            "decl-elsewhere", "bes", f"FetchContent_Declare(bes GIT_REPOSITORY {url} GIT_TAG v1)"
        )
        self.assertBuiltByTheProject(proj, "bes", rev)

    def test_an_index_name_from_another_source_takes_its_place(self):
        # textadept declares lua from lua.org, which the index has from elsewhere, and compiles it.
        url, rev = self.lib_repo("be-sources")
        archive, sha256 = self.lib_archive("be-sources")
        self.registry(
            {"bes": {"version": "1.2.0", "git": url, "rev": rev, "build": "sources",
                     "sources": {"files": ["src/*.c"], "include": ["include"]}}}
        )
        proj = self.project_compiling(
            "decl-lua", "bes", f"FetchContent_Declare(bes URL {archive} URL_HASH SHA256={sha256})"
        )
        self.assertBuiltByTheProject(proj, "bes", sha256)


class FetchContentAnotherSource(DeclaredTestCase):
    def index_base(self):
        url, v1 = self.lib_repo("ix-base")
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        return url

    def declaring(self, label, declaration):
        return self.make_project(
            label,
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    f"project({label.replace('-', '_')} LANGUAGES C CXX)",
                    "include(FetchContent)",
                    declaration,
                    "FetchContent_MakeAvailable(ix-base)",
                    "add_executable(app main.cpp)",
                    "target_link_libraries(app PRIVATE IxBase::ix-base)",
                ),
                "main.cpp": BASE_MAIN,
            },
        )

    def test_a_declaration_from_another_source_is_built_from_that_source(self):
        self.index_base()
        archive, sha256 = self.lib_archive("ix-base")
        proj = self.declaring(
            "decl-other", f"FetchContent_Declare(ix-base URL {archive} URL_HASH SHA256={sha256})"
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn("declared at CMakeLists.txt:4", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / ".mud" / "mud.lock")
        self.assertEqual(locked["ix-base"]["declared"], "true")
        self.assertIn(sha256, locked["ix-base"]["source"])
        [entry] = self.entries("ix-base")
        self.assertIn(sha256, entry.meta["source"])

    def test_the_manifest_takes_the_place_of_a_declaration_of_its_name(self):
        url = self.index_base()
        archive, sha256 = self.lib_archive("ix-base")
        proj = self.declaring(
            "decl-named", f"FetchContent_Declare(ix-base URL {archive} URL_HASH SHA256={sha256})"
        )
        (proj / "mud.toml").write_text(
            '[package]\nname = "decl-named"\nversion = "0.1.0"\n\n'
            '[cmake]\nroot = "CMakeLists.txt"\n\n'
            '[dependencies]\nix-base = "1.2.0"\n',
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNothingTaken(ran)
        locked = _lock_entries(proj / "mud.lock")
        self.assertNotIn("declared", locked["ix-base"])
        self.assertIn(url, locked["ix-base"]["source"])


class FetchContentPopulate(DeclaredTestCase):
    """FetchContent_Populate of declared content: the source is pinned, fetched and handed to
    the configure as FETCHCONTENT_SOURCE_DIR_<NAME>, and nothing is built from it."""

    def payload(self, files):
        """An archive of `files` in one top-level folder, as file:// URL and SHA-256. Its
        CMakeLists.txt would stop the configure if anything added it."""
        staged = self.tmp / "payload-src" / "payload"
        staged.mkdir(parents=True)
        for name, text in {"CMakeLists.txt": 'message(FATAL_ERROR "built")\n', **files}.items():
            (staged / name).write_text(text, encoding="utf-8")
        archive = self.tmp / "payload.tar.gz"
        with tarfile.open(archive, "w:gz") as tar:
            tar.add(staged, arcname="payload")
        return archive.as_uri(), hashlib.sha256(archive.read_bytes()).hexdigest()

    def assertPopulated(self, proj, ran):
        # A package of its own, named after the project, which takes no other's place.
        package = proj.name + "-pp"
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))
        self.assertIn(f"Using {package}, declared at CMakeLists.txt:", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertEqual(locked[package]["declared"], "true")
        self.assertEqual(locked[package]["populate"], "pp")
        self.assertEqual(self.entries(package), [])
        again = self.mud("build", cwd=proj)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        # A clean build directory: the lockfile's pin is used, and the first configure has it.
        self.assertOk(self.mud("clean", cwd=proj))
        rebuilt = self.mud("run", cwd=proj)
        self.assertOk(rebuilt)
        self.assertEqual(rebuilt.out, "value=7\n", msg=repr(rebuilt))
        self.assertEqual(rebuilt.err.count("Configuring"), 1, msg=repr(rebuilt))
        self.assertNothingTaken(rebuilt)

    def test_a_populated_declaration_is_given_its_source(self):
        # tracy, devilutionX and textadept populate this way (CPM.cmake before 0.40 too).
        url, sha256 = self.payload({"helper.cmake": "set(PP_VALUE 7)\n"})
        proj = self.make_project(
            "populate",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate C)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(pp URL {url} URL_HASH SHA256={sha256})",
                    "FetchContent_GetProperties(pp)",
                    "if(NOT pp_POPULATED)",
                    "  FetchContent_Populate(pp)",
                    "endif()",
                    # As CMake's own populate with a folder given: the binary folder is named,
                    # not made.
                    'if(NOT pp_POPULATED OR NOT pp_BINARY_DIR MATCHES "/pp-build$")',
                    '  message(FATAL_ERROR "pp: ${pp_POPULATED} ${pp_BINARY_DIR}")',
                    "endif()",
                    "include(${pp_SOURCE_DIR}/helper.cmake)",
                    "add_executable(app main.c)",
                    "target_compile_definitions(app PRIVATE PP_VALUE=${PP_VALUE})",
                ),
                "main.c": '#include <stdio.h>\nint main(void) { printf("value=%d\\n", PP_VALUE); return 0; }\n',
            },
        )
        self.isolate(proj)
        self.assertPopulated(proj, self.mud("run", cwd=proj))

    def test_a_populate_the_configure_only_warns_about_is_given_its_source(self):
        # Without policy CMP0170 a populate that finds no source is a warning, and the configure
        # succeeds without the content; the build would fail.
        url, sha256 = self.payload({"value.h": "#define PP_VALUE 7\n"})
        proj = self.make_project(
            "populate-warns",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate_warns C)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(pp URL {url} URL_HASH SHA256={sha256})",
                    "FetchContent_Populate(pp)",
                    "add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/value.h",
                    "  COMMAND ${CMAKE_COMMAND} -E copy ${pp_SOURCE_DIR}/value.h ${CMAKE_BINARY_DIR}/value.h)",
                    "add_executable(app main.c ${CMAKE_BINARY_DIR}/value.h)",
                    "target_include_directories(app PRIVATE ${CMAKE_BINARY_DIR})",
                ),
                "main.c": '#include <stdio.h>\n#include "value.h"\nint main(void) { printf("value=%d\\n", PP_VALUE); return 0; }\n',
            },
        )
        self.isolate(proj)
        self.assertPopulated(proj, self.mud("run", cwd=proj))

    def test_a_populate_that_got_nothing_is_said_when_the_configure_goes_on(self):
        # Its source is a command, which mud cannot run for it: the project is built without the
        # content, where plain CMake builds it with it.
        proj = self.make_project(
            "populate-command",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate_command C)",
                    "include(FetchContent)",
                    "FetchContent_Declare(pp DOWNLOAD_COMMAND",
                    "  ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/data <SOURCE_DIR>)",
                    "FetchContent_Populate(pp)",
                    "add_executable(app main.c)",
                    "if(EXISTS ${pp_SOURCE_DIR}/feature.h)",
                    "  target_compile_definitions(app PRIVATE HAVE_FEATURE)",
                    "endif()",
                ),
                "main.c": "int main(void) { return 0; }\n",
                "data/feature.h": "",
            },
        )
        self.isolate(proj)
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        warnings = [line for line in built.err.splitlines() if line.startswith("warning: ")]
        self.assertEqual(len(warnings), 1, msg=repr(built))
        self.assertIn("`populate-command` is configured without a download mud stopped: "
                      "`pp` with FetchContent_Populate, at CMakeLists.txt:6",
                      warnings[0], msg=repr(built))

    def test_the_populated_source_of_an_index_package_takes_no_place(self):
        # tracy populates imgui from the index's repository: what is populated answers to no
        # URL, and the index's package stays the index's.
        url, v1 = self.lib_repo("ix-base", tag="v1")
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.make_project(
            "populate-index",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate_index CXX)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(mybase GIT_REPOSITORY {url} GIT_TAG v1)",
                    "FetchContent_Populate(mybase)",
                    "add_executable(app main.cpp ${mybase_SOURCE_DIR}/src/ix_base.cpp)",
                    "target_include_directories(app PRIVATE ${mybase_SOURCE_DIR}/include)",
                ),
                "main.cpp": BASE_MAIN,
            },
        )
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertEqual(self.entries("ix-base"), [])
        self.assertIn("populate-index-mybase", _lock_entries(proj / "mud.lock"))

    def test_a_populated_repository_comes_with_its_submodules(self):
        # As FetchContent clones it: devilutionX compiles libzt's sources from its submodules.
        url, _ = self.lib_repo("ix-base", tag="v1")
        helper = self.make_project(Path("libs") / "sub", {"sub.h": "#define SUB_VALUE 7\n"})
        self._git(helper, "init", "--quiet")
        self._git(helper, "add", "--all")
        self._git(helper, "commit", "--quiet", "--message", "sub")
        repo = self.tmp / "libs" / "ix-base"
        self._git(repo, "-c", "protocol.file.allow=always", "submodule", "add", "--quiet",
                  helper.as_uri(), "ext/sub")
        self._git(repo, "commit", "--quiet", "--message", "with a submodule")
        self._git(repo, "tag", "v2")
        self.registry({})
        proj = self.make_project(
            "populate-sub",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate_sub C)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(withsub GIT_REPOSITORY {url} GIT_TAG v2)",
                    "FetchContent_Populate(withsub)",
                    "add_executable(app main.c)",
                    "target_include_directories(app PRIVATE ${withsub_SOURCE_DIR}/ext/sub)",
                ),
                "main.c": '#include <stdio.h>\n#include "sub.h"\nint main(void) { printf("value=%d\\n", SUB_VALUE); return 0; }\n',
            },
        )
        self.isolate(proj)
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))

    def test_a_populate_through_cpm_without_a_declaration_is_given_its_source(self):
        # tracy's CPM.cmake populates its DOWNLOAD_ONLY packages (imgui) in the direct form,
        # which takes no folder from CMake; CPM itself takes CPM_<name>_SOURCE. This
        # CPMAddPackage keeps to that contract of CPM's.
        file_url, sha256 = self.payload({"helper.cmake": "set(PP_VALUE 7)\n"})
        # Over HTTP: the direct form downloads whatever FETCHCONTENT_FULLY_DISCONNECTED says,
        # and a file:// URL works offline.
        body = (self.tmp / "payload.tar.gz").read_bytes()
        served = []

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                served.append(self.path)
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, format, *args):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f"http://127.0.0.1:{server.server_address[1]}/payload.tar.gz"
        proj = self.make_project(
            "populate-cpm",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(populate_cpm C)",
                    "include(FetchContent)",
                    "function(CPMAddPackage name url hash)",
                    '  if(NOT "${CPM_${name}_SOURCE}" STREQUAL "")',
                    '    set(${name}_SOURCE_DIR "${CPM_${name}_SOURCE}" PARENT_SCOPE)',
                    "    return()",
                    "  endif()",
                    "  FetchContent_Populate(${name} URL ${url} URL_HASH SHA256=${hash}",
                    "    SOURCE_DIR ${CMAKE_BINARY_DIR}/${name}-src)",
                    "  set(${name}_SOURCE_DIR ${CMAKE_BINARY_DIR}/${name}-src PARENT_SCOPE)",
                    "endfunction()",
                    f"CPMAddPackage(pp {url} {sha256})",
                    "include(${pp_SOURCE_DIR}/helper.cmake)",
                    "add_executable(app main.c)",
                    "target_compile_definitions(app PRIVATE PP_VALUE=${PP_VALUE})",
                ),
                "main.c": '#include <stdio.h>\nint main(void) { printf("value=%d\\n", PP_VALUE); return 0; }\n',
            },
        )
        env = self.env()
        env["NO_PROXY"] = env["no_proxy"] = "127.0.0.1"
        self.isolate(proj)
        ran = self.mud("run", cwd=proj, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))
        # Named at the CPMAddPackage call.
        self.assertIn("Using populate-cpm-pp, declared at CMakeLists.txt:13", ran.err, msg=repr(ran))
        self.assertTrue(served, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertEqual(locked["populate-cpm-pp"]["populate"], "pp")


class FetchContentRemoteBranch(DeclaredTestCase):
    def test_a_remote_qualified_branch_is_the_branch(self):
        # pistache: GIT_TAG origin/main, populated and then added as a subdirectory.
        url, _ = self.lib_repo("ix-base", tag="v1")
        self.registry({})
        for label, take, links in (
            ("made-available", ["FetchContent_MakeAvailable(Base)"], "IxBase::ix-base"),
            (
                "populated",
                [
                    "if(NOT Base_POPULATED)",
                    "  FetchContent_Populate(Base)",
                    "  add_subdirectory(${base_SOURCE_DIR} ${base_BINARY_DIR})",
                    "endif()",
                ],
                "ix-base",
            ),
        ):
            with self.subTest(form=label):
                proj = self.make_project(
                    "branch-" + label,
                    {
                        "CMakeLists.txt": _cmake(
                            "cmake_minimum_required(VERSION 3.20)",
                            "project(branch CXX)",
                            "include(FetchContent)",
                            f"FetchContent_Declare(Base GIT_REPOSITORY {url} GIT_TAG origin/main GIT_SHALLOW true)",
                            *take,
                            "add_executable(app main.cpp)",
                            f"target_link_libraries(app PRIVATE {links})",
                        ),
                        "main.cpp": BASE_MAIN,
                    },
                )
                self.isolate(proj)
                ran = self.mud("run", cwd=proj)
                self.assertOk(ran)
                self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
                lock = (proj / "mud.lock").read_text(encoding="utf-8")
                self.assertIn(f"git+{url}?branch=main#", lock)
                self.assertOk(self.mud("clean", cwd=proj))
                again = self.mud("run", cwd=proj)
                self.assertOk(again)
                self.assertEqual(again.err.count("Configuring"), 1, msg=repr(again))


class FetchContentSettings(DeclaredTestCase):
    """What a declaration says of its source besides where it is: SOURCE_SUBDIR, and the
    submodules the declared version has."""

    def test_source_subdir_says_where_the_cmake_build_is(self):
        url, _ = self.lib_repo("basic-subdir")
        self.registry({})
        proj = self.make_project(
            "decl-subdir",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(decl_subdir CXX)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(basic-subdir GIT_REPOSITORY {url} GIT_TAG v1 SOURCE_SUBDIR sub)",
                    "FetchContent_MakeAvailable(basic-subdir)",
                    "add_executable(app main.cpp)",
                    "target_link_libraries(app PRIVATE basic-subdir::basic-subdir)",
                ),
                "main.cpp": '#include <cstdio>\n#include "basic_subdir.hpp"\nint main() { std::printf("%d\\n", basic_subdir_value()); }\n',
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "55\n", msg=repr(ran))
        self.assertEqual(len(self.entries("basic-subdir")), 1)

    def test_a_source_subdir_with_no_cmakelists_makes_it_only_fetched(self):
        # slang: Boost.Regex with SOURCE_SUBDIR _no_build_, for its headers; the root
        # CMakeLists.txt installs nothing.
        url, _ = self.lib_repo("ix-no-install")
        self.registry({})
        proj = self.make_project(
            "decl-no-build",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(decl_no_build CXX)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(noinst GIT_REPOSITORY {url} GIT_TAG v1 SOURCE_SUBDIR _no_build_)",
                    "FetchContent_MakeAvailable(noinst)",
                    "add_executable(app main.cpp ${noinst_SOURCE_DIR}/src/ix_no_install.cpp)",
                    "target_include_directories(app PRIVATE ${noinst_SOURCE_DIR}/include)",
                ),
                "main.cpp": '#include <cstdio>\n#include "ix_no_install.hpp"\nint main() { std::printf("%d\\n", ix_no_install_value()); }\n',
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "910\n", msg=repr(ran))
        self.assertEqual(self.entries("noinst"), [])

    def test_the_index_submodules_a_declared_version_lacks_are_left_out(self):
        # Box2D declares nativefiledialog-extended v1.3.0; the index entry, at v1.4.1, lists a
        # submodule that v1.3.0 does not have.
        url, v1 = self.lib_repo("ix-base", tag="v1")
        helper = self.make_project(Path("libs") / "wp", {"wp.h": "\n"})
        self._git(helper, "init", "--quiet")
        self._git(helper, "add", "--all")
        self._git(helper, "commit", "--quiet", "--message", "wp")
        repo = self.tmp / "libs" / "ix-base"
        self._git(repo, "-c", "protocol.file.allow=always", "submodule", "add", "--quiet",
                  helper.as_uri(), "3ps/wp")
        self._git(repo, "commit", "--quiet", "--message", "with a submodule")
        self._git(repo, "tag", "v2")
        v2 = self._git(repo, "rev-parse", "HEAD")
        self.registry(
            {"ix-base": {"version": "2.0.0", "git": url, "tag": "v2", "rev": v2, "find": ["IxBase"],
                         "submodules": ["3ps/wp"]}}
        )
        proj = self.make_project(
            "decl-submodules",
            {
                "CMakeLists.txt": _cmake(
                    "cmake_minimum_required(VERSION 3.24)",
                    "project(decl_submodules CXX)",
                    "include(FetchContent)",
                    f"FetchContent_Declare(ix-base GIT_REPOSITORY {url} GIT_TAG v1)",
                    "FetchContent_MakeAvailable(ix-base)",
                    "add_executable(app main.cpp)",
                    "target_link_libraries(app PRIVATE IxBase::ix-base)",
                ),
                "main.cpp": BASE_MAIN,
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertIn(v1, _lock_entries(proj / ".mud" / "mud.lock")["ix-base"]["source"])


def mudtest_os():
    return {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")


if __name__ == "__main__":
    unittest.main()
