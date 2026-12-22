"""FetchContent declarations of the project's own CMake: docs/contracts/wrapped.md,
"FetchContent declarations". The declared sources are local git repositories and archives."""

import hashlib
import json
import re
import sys
import unittest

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


class FetchContentDeclared(MudTestCase):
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
        self.assertEqual(self.project_entries(proj) - before, {"compile_commands.json"})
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
        self.assertNotIn("Using", again.err, msg=repr(again))

        # Kept by `mud clean`, like mud.lock, and used again without asking the remote.
        self.assertOk(self.mud("clean", cwd=proj))
        self.assertTrue((proj / ".mud" / "mud.lock").is_file())
        rebuilt = self.mud("run", cwd=proj)
        self.assertOk(rebuilt)
        self.assertEqual(rebuilt.out, "base=202\n", msg=repr(rebuilt))
        self.assertNotIn("Using", rebuilt.err, msg=repr(rebuilt))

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
        self.assertNotIn("Using", ran.err, msg=repr(ran))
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
        self.assertEqual(again.err.count("Configuring"), 1, msg=repr(again))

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
        self.assertIn("Configuring", again.err, msg=repr(again))
        self.assertNotIn("Using", again.err, msg=repr(again))
        self.assertIn("ix-base", _lock_entries(lock))

        # Without the declaration the find_package alone does not keep it.
        text = cmakelists.read_text(encoding="utf-8")
        for line in fallback[1:]:
            text = text.replace(line + "\n", "")
        cmakelists.write_text(text.replace("IxBase::ix-base", ""), encoding="utf-8")
        (proj / "main.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertFalse(lock.exists())

    def test_a_declaration_with_a_patch_is_built_unpatched_and_the_error_says_so(self):
        # userver declares Boost through CPM.cmake with PATCHES, behind a find_package of it:
        # mud does not apply the patch, and when the source fails without it, the error says so
        # and names the index's copy, which answers the find_package instead.
        url, v1, _ = self.base_repo()
        original = (self.tmp / "libs" / "ix-base" / "CMakeLists.txt").read_text(encoding="utf-8")
        self.lib_commit(
            "ix-base",
            {"CMakeLists.txt": original + 'message(FATAL_ERROR "this source needs fix.patch")\n'},
        )
        self._git(self.tmp / "libs" / "ix-base", "tag", "v3")
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": url, "tag": "v1", "rev": v1, "find": ["IxBase"]}}
        )
        proj = self.declaring_project(
            "decl-patched",
            [
                "find_package(IxBase QUIET)",
                "if(NOT IxBase_FOUND)",
                f"  FetchContent_Declare(my_base GIT_REPOSITORY {url} GIT_TAG v3",
                "    PATCH_COMMAND git apply ${CMAKE_CURRENT_SOURCE_DIR}/fix.patch)",
                "  FetchContent_MakeAvailable(my_base)",
                "endif()",
            ],
            "IxBase::ix-base",
            extra=(),
        )
        (proj / "fix.patch").write_text("", encoding="utf-8")
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertIn("`ix-base` is declared with a patch (fix.patch), which mud does not apply",
                      failed.err, msg=repr(failed))
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("configuring `ix-base` failed", message, msg=repr(failed))
        self.assertIn("patches its source (fix.patch)", help_line, msg=repr(failed))
        self.assertTrue(help_line.endswith(": mud add ix-base"), msg=repr(failed))

        self.assertOk(self.mud("add", "ix-base", cwd=proj))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "base=101\n", msg=repr(ran))
        self.assertNotIn("Using", ran.err, msg=repr(ran))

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
class FetchContentInTree(MudTestCase):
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
        self.assertNotIn("(not built)", tree.out, msg=repr(tree))
        # The decision stands: after `mud clean` nothing is tried in the store again.
        self.assertOk(self.mud("clean", cwd=proj))
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, ran.out, msg=repr(again))
        self.assertNotIn("Using", again.err, msg=repr(again))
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


class FetchContentSourceOnly(MudTestCase):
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


class FetchContentAnotherSource(MudTestCase):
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
        self.assertNotIn("Using", ran.err, msg=repr(ran))
        locked = _lock_entries(proj / "mud.lock")
        self.assertNotIn("declared", locked["ix-base"])
        self.assertIn(url, locked["ix-base"]["source"])


def mudtest_os():
    return {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")


if __name__ == "__main__":
    unittest.main()
