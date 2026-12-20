"""FetchContent declarations of the project's own CMake: docs/contracts/wrapped.md,
"FetchContent declarations". The declared sources are local git repositories and archives."""

import hashlib
import json
import re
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

    def test_a_library_without_a_usable_install_is_an_error_that_says_what_to_do(self):
        url, _ = self.lib_repo("ix-no-install")
        self.registry({})
        proj = self.declaring_project(
            "decl-no-install",
            [f"FetchContent_Declare(noinst GIT_REPOSITORY {url} GIT_TAG v1)",
             "FetchContent_MakeAvailable(noinst)"],
            "noinst",
            main="int main() { return 0; }\n",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`noinst` installs nothing", message, msg=repr(failed))
        self.assertIn("mud.toml", help_line, msg=repr(failed))
        self.assertIn("CMakeLists.txt:4", help_line, msg=repr(failed))
        # Nothing is recorded for a declaration that could not be built.
        self.assertFalse((proj / ".mud" / "mud.lock").exists())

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


if __name__ == "__main__":
    unittest.main()
