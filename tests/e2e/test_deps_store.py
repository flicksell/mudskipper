"""End-to-end tests for the dependency store: sharing across projects,
key sensitivity (options, profile, --release), recovery and concurrency."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys
import threading
import unittest

import mudtest
from mudtest import MudTestCase


def manifest(name="demo", rest="", cpp=20):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = {cpp}\n{rest}'


def unpack_entries(raw, mud_home, name):
    items = raw.items() if isinstance(raw, dict) else raw
    result = []
    for item in items:
        if isinstance(item, dict):
            result.append((mud_home / "store" / f'{name}-{item["key"][:16]}', item))
        elif isinstance(item, tuple) and len(item) == 2:
            first, second = item
            if isinstance(second, dict):
                result.append((Path(first), second))
            else:
                result.append((Path(second), first))
        elif hasattr(item, "path") and hasattr(item, "meta"):
            result.append((Path(item.path), item.meta))
        else:
            raise TypeError(f"unexpected entry shape from entries(): {item!r}")
    return result


def has_dep_status(res, verb, dep_name):
    prefix = f"{verb:>12} {dep_name}"
    return any(line == prefix or line.startswith(prefix + " ") for line in res.err.splitlines())


LEAF_MAIN = (
    '#include <cstdio>\n'
    '#include "basic_leaf.hpp"\n'
    'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n'
)

SLOW_MAIN = (
    '#include <cstdio>\n'
    '#include "basic_slow.hpp"\n'
    'int main() { std::printf("slow=%d\\n", basic_slow_value()); return 0; }\n'
)


class StoreSharingAndKeysTest(MudTestCase):
    """store.md: sharing entries across projects, distinct options/profiles and --release."""

    CONFIGURING = f"{'Configuring':>12} "

    def test_a_mud_that_builds_libraries_in_another_way_says_so_once(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        dep = f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n'
        proj = self.make_project("upgraded", {"mud.toml": manifest(rest=dep), "src/main.cpp": LEAF_MAIN})
        said = "each is built once more"
        first = self.mud("build", cwd=proj)
        self.assertOk(first)
        self.assertNotIn(said, first.err)
        # As one that built them in another way left it. A new mud never takes the fast path.
        path = proj / ".mud" / "state.json"
        state = json.loads(path.read_text(encoding="utf-8"))
        path.write_text(json.dumps({**state, "mud_abi": {"dev": 1}, "hash": ""}), encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertRegex(res.err, r"(?m)^ +Using mud \S+, which builds libraries in another way than "
                                  r"the version before: each is built once more, unless it has been already$")
        self.assertNotIn(said, self.mud("build", cwd=proj).err)
        # Each profile has its own libraries.
        self.assertOk(self.mud("build", "--release", cwd=proj))
        state = json.loads(path.read_text(encoding="utf-8"))
        path.write_text(json.dumps({**state, "mud_abi": {"dev": 1, "release": 1}, "hash": ""}), encoding="utf-8")
        for profile in ((), ("--release",)):
            self.assertIn(said, self.mud("build", *profile, cwd=proj).err)
            self.assertNotIn(said, self.mud("build", *profile, cwd=proj).err)
        # One without libraries has nothing to say.
        plain = self.make_project("plain", {"mud.toml": manifest(), "src/main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("build", cwd=plain))
        path = plain / ".mud" / "state.json"
        state = json.loads(path.read_text(encoding="utf-8"))
        path.write_text(json.dumps({**state, "mud_abi": {"dev": 1}, "hash": ""}), encoding="utf-8")
        self.assertNotIn(said, self.mud("build", cwd=plain).err)

    @unittest.skipIf(os.name == "nt", "a library's build finds no pkg-config on Windows")
    def test_a_home_that_was_moved(self):
        # A library that asks pkg-config for another one gets it from where the store is now. A
        # folder that is gone would leave its header to the machine's copy, without a word.
        low = self.path_lib("low", "add_library(low STATIC low.c)\ninstall(TARGETS low)\n"
                            "file(WRITE ${CMAKE_BINARY_DIR}/low.pc \"prefix=${CMAKE_INSTALL_PREFIX}\\n"
                            "Name: low\\nDescription: low\\nVersion: 1\\nLibs: -L\\${prefix}/lib -llow\\n"
                            "Cflags: -I\\${prefix}/include\\n\")\n"
                            "install(FILES ${CMAKE_BINARY_DIR}/low.pc DESTINATION lib/pkgconfig)\n"
                            "install(FILES low.h DESTINATION include)\n",
                            {"low.c": "int low(void) { return 1; }\n", "low.h": "int low(void);\n"})
        high = self.path_lib("high", "find_package(PkgConfig REQUIRED)\npkg_check_modules(LOW REQUIRED low)\n"
                             "foreach(folder IN LISTS LOW_INCLUDE_DIRS LOW_LIBRARY_DIRS)\n"
                             "  if(NOT IS_DIRECTORY ${folder})\n    message(FATAL_ERROR \"${folder} is gone\")\n  endif()\n"
                             "endforeach()\nadd_library(high STATIC high.c)\ninstall(TARGETS high EXPORT high)\n"
                             "install(EXPORT high FILE high-config.cmake NAMESPACE high:: DESTINATION lib/cmake/high)\n",
                             {"high.c": "int high(void) { return 2; }\n"})
        rest = f'\n[dependencies]\nlow = {{ path = "{low}" }}\n'
        proj = self.make_project("moved", {"mud.toml": manifest(rest=rest), "src/main.cpp": "int main() {}\n"})
        self.assertOk(self.mud("build", cwd=proj))
        self.home = self.home.rename(self.home.with_name("elsewhere"))
        (proj / "mud.toml").write_text(manifest(rest=rest + f'high = {{ path = "{high}", deps = ["low"] }}\n'), encoding="utf-8")
        built = self.mud("build", cwd=proj)
        self.assertOk(built)
        self.assertFalse(has_dep_status(built, "Building", "low"), msg=repr(built))

        # Without its name in `deps`, the error says that it belongs there: for a library of the index.
        self.registry({"low": {"version": "1.0.0", "url": "https://example.com/low.tar.gz", "sha256": "0" * 64}})
        (proj / "mud.toml").write_text(manifest(rest=f'\n[dependencies]\nhigh = {{ path = "{high}" }}\n'), encoding="utf-8")
        failed = self.mud("build", cwd=proj)
        self.assertEqual(failed.code, 1, msg=repr(failed))
        self.assertIn('it asks pkg-config for a library, which its entry has to name: deps = ["low"]', failed.err)

    def path_lib(self, name, cmake, files):
        """A library in a folder of its own, by its CMake code after project(); its path."""
        folder = self.make_project(f"{name}-src", {
            "CMakeLists.txt": f"cmake_minimum_required(VERSION 3.20)\nproject({name} C)\n{cmake}", **files})
        return folder.as_posix()

    def test_one_entry_shared_by_two_projects(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        dep = f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n'
        proj1 = self.make_project("share-one", {"mud.toml": manifest("one", dep), "src/main.cpp": LEAF_MAIN})
        proj2 = self.make_project("share-two", {"mud.toml": manifest("two", dep), "src/main.cpp": LEAF_MAIN})

        res1 = self.mud("run", cwd=proj1)
        self.assertOk(res1)
        self.assertEqual(res1.out, "leaf=42\n", msg=repr(res1))
        self.assertTrue(has_dep_status(res1, "Building", "basic-leaf"), msg=repr(res1))

        mud_home = Path(self.env()["MUD_HOME"])
        entries1 = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")
        self.assertEqual(len(entries1), 1)
        key1 = entries1[0][1]["key"]

        # Second project with the identical dependency reuses the store entry without fetching or building it.
        res2 = self.mud("run", cwd=proj2)
        self.assertOk(res2)
        self.assertEqual(res2.out, "leaf=42\n", msg=repr(res2))
        self.assertFalse(has_dep_status(res2, "Fetching", "basic-leaf"), msg=repr(res2))
        self.assertFalse(has_dep_status(res2, "Building", "basic-leaf"), msg=repr(res2))

        entries2 = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")
        self.assertEqual(len(entries2), 1)
        self.assertEqual(entries2[0][1]["key"], key1)

    def test_a_shared_entry_has_the_version_each_project_knows_it_by(self):
        # One project takes the commit by its hash, the other from the index: one entry.
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.3.0", "git": url, "rev": rev}})
        dependencies = {
            "by-commit": (f'basic-leaf = {{ git = "{url}", rev = "{rev}" }}', "Version: 0\n"),
            "by-index": ('basic-leaf = "1.0"', "Version: 1.3.0\n"),
        }
        for order in (["by-commit", "by-index"], ["by-index", "by-commit"]):
            shutil.rmtree(self.home / "store", ignore_errors=True)
            for name in order:
                with self.subTest(name, order=order):
                    line, version = dependencies[name]
                    proj = self.make_project(
                        f"{name}-{order.index(name)}",
                        {
                            "mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                            f'[cmake]\nroot = "CMakeLists.txt"\n\n[dependencies]\n{line}\n',
                            # Naming pkg-config is what has mud write a .pc file for it.
                            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.28)\n"
                            "project(app CXX)\n"
                            "find_package(basic-leaf REQUIRED)\n"
                            "# pkg_check_modules(LEAF basic-leaf>=1.3)\n"
                            "add_executable(app main.cpp)\n"
                            "target_link_libraries(app PRIVATE basic-leaf::basic-leaf)\n",
                            "main.cpp": LEAF_MAIN,
                        },
                    )
                    self.assertOk(self.mud("build", cwd=proj))
                    module = proj / ".mud" / "pc" / "dev" / "basic-leaf.pc"
                    self.assertIn(version, module.read_text(encoding="utf-8"))
            self.assertEqual(len(self.entries("basic-leaf")), 1)

    def test_different_option_gives_different_store_entry(self):
        url, _ = self.lib_repo("basic-opts", tag="v1", branch="main")
        main_cpp = '#include <cstdio>\n#include "basic_opts.hpp"\nint main() { std::printf("%d\\n", basic_opts_num()); return 0; }\n'
        proj1 = self.make_project(
            "opt-10",
            {
                "mud.toml": manifest(
                    "opt10", f'\n[dependencies]\nbasic-opts = {{ git = "{url}", tag = "v1", options = {{ BASIC_NUM = 10 }} }}\n'
                ),
                "src/main.cpp": main_cpp,
            },
        )
        proj2 = self.make_project(
            "opt-20",
            {
                "mud.toml": manifest(
                    "opt20", f'\n[dependencies]\nbasic-opts = {{ git = "{url}", tag = "v1", options = {{ BASIC_NUM = 20 }} }}\n'
                ),
                "src/main.cpp": main_cpp,
            },
        )

        res1 = self.mud("run", cwd=proj1)
        self.assertOk(res1)
        self.assertEqual(res1.out, "10\n", msg=repr(res1))

        res2 = self.mud("run", cwd=proj2)
        self.assertOk(res2)
        self.assertEqual(res2.out, "20\n", msg=repr(res2))
        self.assertTrue(has_dep_status(res2, "Building", "basic-opts"), msg=repr(res2))

        mud_home = Path(self.env()["MUD_HOME"])
        entries = unpack_entries(self.entries("basic-opts"), mud_home, "basic-opts")
        self.assertEqual(len(entries), 2)
        self.assertEqual(len({meta["key"] for _, meta in entries}), 2)

        # Rebuilding proj1 still uses its cached entry.
        again1 = self.mud("run", cwd=proj1)
        self.assertOk(again1)
        self.assertEqual(again1.out, "10\n", msg=repr(again1))
        self.assertFalse(has_dep_status(again1, "Building", "basic-opts"), msg=repr(again1))

    def test_release_profile_and_cpp_profile_give_different_entries(self):
        leaf_url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "release-prof",
            {
                "mud.toml": manifest("rel_app", f'\n[dependencies]\nbasic-leaf = {{ git = "{leaf_url}", tag = "v1" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        dev_res = self.mud("run", cwd=proj)
        self.assertOk(dev_res)
        self.assertEqual(dev_res.out, "leaf=42\n", msg=repr(dev_res))

        rel_res = self.mud("run", "--release", cwd=proj)
        self.assertOk(rel_res)
        self.assertEqual(rel_res.out, "leaf=42\n", msg=repr(rel_res))
        self.assertTrue(has_dep_status(rel_res, "Building", "basic-leaf"), msg=repr(rel_res))

        mud_home = Path(self.env()["MUD_HOME"])
        leaf_entries = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")
        self.assertEqual(len(leaf_entries), 2)
        self.assertEqual(len({meta["key"] for _, meta in leaf_entries}), 2)

        # Second --release build does no work.
        rel_again = self.mud("build", "--release", cwd=proj)
        self.assertOk(rel_again)
        self.assertNotIn(self.CONFIGURING, rel_again.err, msg=repr(rel_again))
        self.assertFalse(has_dep_status(rel_again, "Building", "basic-leaf"), msg=repr(rel_again))

        # Different C++ standard also produces distinct entries.
        cpp_url, _ = self.lib_repo("basic-cpp", tag="v1", branch="main")
        cpp_main = '#include <cstdio>\n#include "basic_cpp.hpp"\nint main() { std::printf("%d\\n", basic_cpp_std()); return 0; }\n'
        p17 = self.make_project(
            "prof-17",
            {
                "mud.toml": manifest("p17", f'\n[dependencies]\nbasic-cpp = {{ git = "{cpp_url}", tag = "v1" }}\n', cpp=17),
                "src/main.cpp": cpp_main,
            },
        )
        p20 = self.make_project(
            "prof-20",
            {
                "mud.toml": manifest("p20", f'\n[dependencies]\nbasic-cpp = {{ git = "{cpp_url}", tag = "v1" }}\n', cpp=20),
                "src/main.cpp": cpp_main,
            },
        )
        r17 = self.mud("run", cwd=p17)
        r20 = self.mud("run", cwd=p20)
        self.assertOk(r17)
        self.assertOk(r20)
        self.assertEqual(r17.out, "17\n", msg=repr(r17))
        self.assertEqual(r20.out, "20\n", msg=repr(r20))
        cpp_entries = unpack_entries(self.entries("basic-cpp"), mud_home, "basic-cpp")
        self.assertEqual(len(cpp_entries), 2)
        self.assertEqual(len({meta["key"] for _, meta in cpp_entries}), 2)

    def test_relative_mud_home_with_dependency(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "rel-home",
            {
                "mud.toml": manifest("rel_home", f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        env = self.env()
        env["MUD_HOME"] = "./home"

        res = self.mud("run", cwd=proj, env=env)
        self.assertOk(res)
        self.assertEqual(res.out, "leaf=42\n", msg=repr(res))

        metas = list((proj / "home" / "store").glob("basic-leaf-*/.mud-meta.json"))
        self.assertEqual(len(metas), 1, msg=f"expected store entry under ./home/store, got {metas!r}")


class StoreInstallTest(MudTestCase):
    """store.md, "Building an entry", step 7: install scripts see the entry's final place."""

    def test_install_script_joining_destdir_and_prefix(self):
        # As Catch2 writes its .pc files; on Windows `$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}`
        # with DESTDIR set would join two drive paths.
        url, _ = self.lib_repo("basic-script", tag="v1", branch="main")
        proj = self.make_project(
            "install-script",
            {
                "mud.toml": manifest("script", f'\n[dependencies]\nbasic-script = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": (
                    '#include <cstdio>\n'
                    '#include "basic_script.hpp"\n'
                    'int main() { std::printf("script=%d\\n", basic_script_value()); return 0; }\n'
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "script=42\n", msg=repr(res))

        mud_home = Path(self.env()["MUD_HOME"])
        entry_path, _ = unpack_entries(self.entries("basic-script"), mud_home, "basic-script")[0]
        recorded = (entry_path / "share" / "basic-script" / "prefix.txt").read_text(encoding="utf-8")

        def same(path):
            return os.path.normcase(os.path.realpath(path))

        self.assertEqual(same(recorded), same(entry_path))
        leftovers = [p.name for p in (mud_home / "store").iterdir() if ".tmp-" in p.name]
        self.assertEqual(leftovers, [])


class StoreRecoveryTest(MudTestCase):
    """store.md & testing.md: deleted entries, incomplete entries and failed builds."""

    def test_a_library_with_too_long_object_paths_is_built_with_short_ones(self):
        """CMake warns that an object file's path is longer than the compiler takes."""
        url, rev = self.lib_repo("long-paths")
        proj = self.make_project(
            "app",
            {
                "mud.toml": manifest(
                    rest=f'\n[dependencies]\nlong-paths = {{ git = "{url}", rev = "{rev}" }}\n'
                ),
                "src/main.cpp": '#include <cstdio>\n#include "long_paths.hpp"\n'
                'int main() { std::printf("%d\\n", long_paths_value()); }\n',
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out.strip(), "2", msg=repr(res))

    def test_deleted_store_entry_and_deleted_src_are_rebuilt(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "recover-del",
            {
                "mud.toml": manifest("rec_del", f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        self.assertOk(self.mud("run", cwd=proj))
        mud_home = Path(self.env()["MUD_HOME"])
        entry_path, meta = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")[0]
        self.assertTrue((entry_path / ".mud-meta.json").is_file())

        # Delete the store entry without changing anything in the project.
        shutil.rmtree(entry_path)
        self.assertEqual(len(self.entries("basic-leaf")), 0)

        rebuilt = self.mud("build", cwd=proj)
        self.assertOk(rebuilt)
        self.assertTrue(has_dep_status(rebuilt, "Building", "basic-leaf"), msg=repr(rebuilt))
        self.assertFalse(has_dep_status(rebuilt, "Fetching", "basic-leaf"), msg=repr(rebuilt))
        self.assertTrue((entry_path / ".mud-meta.json").is_file())
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "leaf=42\n", msg=repr(ran))

        # Deleting both the store entry and unpacked sources causes a re-fetch and rebuild.
        shutil.rmtree(entry_path)
        src_dir = mud_home / "src"
        if src_dir.exists():
            mudtest.remove_tree(src_dir)
        refetched = self.mud("build", cwd=proj)
        self.assertOk(refetched)
        self.assertTrue(has_dep_status(refetched, "Fetching", "basic-leaf"), msg=repr(refetched))
        self.assertTrue(has_dep_status(refetched, "Building", "basic-leaf"), msg=repr(refetched))
        after_entries = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")
        self.assertEqual(len(after_entries), 1)
        self.assertEqual(after_entries[0][1]["key"], meta["key"])

    def test_interrupted_entry_without_meta_is_rebuilt_cleanly(self):
        url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "recover-meta",
            {
                "mud.toml": manifest("rec_meta", f'\n[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        mud_home = Path(self.env()["MUD_HOME"])
        entry_path, _ = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")[0]

        # Simulate a crash before .mud-meta.json was written, leaving partial junk behind.
        (entry_path / ".mud-meta.json").unlink()
        junk = entry_path / "half-installed.junk"
        junk.write_text("partial\n", encoding="utf-8")
        self.assertEqual(len(self.entries("basic-leaf")), 0)

        rebuilt = self.mud("build", cwd=proj)
        self.assertOk(rebuilt)
        self.assertTrue(has_dep_status(rebuilt, "Building", "basic-leaf"), msg=repr(rebuilt))
        self.assertFalse(junk.exists(), msg="stale files from an incomplete entry must be removed")
        self.assertTrue((entry_path / ".mud-meta.json").is_file())

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "leaf=42\n", msg=repr(ran))

    def test_failed_build_and_stale_staging_leave_nothing_half_installed(self):
        fail_build_url, _ = self.lib_repo("basic-fail-build", tag="v1", branch="main")
        fail_install_url, _ = self.lib_repo("basic-fail-install", tag="v1", branch="main")
        mud_home = Path(self.env()["MUD_HOME"])

        for name, url in (("basic-fail-build", fail_build_url), ("basic-fail-install", fail_install_url)):
            with self.subTest(dep=name):
                proj = self.make_project(
                    f"half-{name}",
                    {
                        "mud.toml": manifest("half", f'\n[dependencies]\n{name} = {{ git = "{url}", tag = "v1" }}\n'),
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 1)
                self.assertEqual(len(self.entries(name)), 0)
                store_dir = mud_home / "store"
                if store_dir.exists():
                    leftovers = [p.name for p in store_dir.iterdir() if p.name.startswith(f"{name}-")]
                    self.assertEqual(leftovers, [], msg=f"half-installed store leftovers: {leftovers}")

        # A leftover staging folder from a dead process does not block a fresh build and is cleaned up.
        leaf_url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        proj = self.make_project(
            "stale-tmp",
            {
                "mud.toml": manifest("stale", f'\n[dependencies]\nbasic-leaf = {{ git = "{leaf_url}", tag = "v1" }}\n'),
                "src/main.cpp": LEAF_MAIN,
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        entry_path, _ = unpack_entries(self.entries("basic-leaf"), mud_home, "basic-leaf")[0]
        shutil.rmtree(entry_path)

        dead = subprocess.Popen([sys.executable, "-c", "pass"])
        dead.wait()
        stale_stage = entry_path.parent / f"{entry_path.name}.tmp-{dead.pid}"
        stale_stage.mkdir(parents=True)
        (stale_stage / "partial").write_text("x\n", encoding="utf-8")

        rebuilt = self.mud("run", cwd=proj)
        self.assertOk(rebuilt)
        self.assertEqual(rebuilt.out, "leaf=42\n", msg=repr(rebuilt))
        self.assertFalse(stale_stage.exists(), msg="dead staging folder should be deleted when next seen")


class StoreConcurrencyTest(MudTestCase):
    """store.md & testing.md: two mud builds started together both succeed."""

    def test_two_builds_sharing_dependency_build_it_once(self):
        url, _ = self.lib_repo("basic-slow", tag="v1", branch="main")
        dep = f'\n[dependencies]\nbasic-slow = {{ git = "{url}", tag = "v1" }}\n'
        proj1 = self.make_project("conc-one", {"mud.toml": manifest("one", dep), "src/main.cpp": SLOW_MAIN})
        proj2 = self.make_project("conc-two", {"mud.toml": manifest("two", dep), "src/main.cpp": SLOW_MAIN})

        barrier = threading.Barrier(2)

        def build(proj):
            barrier.wait()
            return self.mud("build", cwd=proj)

        with ThreadPoolExecutor(max_workers=2) as pool:
            f1 = pool.submit(build, proj1)
            f2 = pool.submit(build, proj2)
            res1, res2 = f1.result(), f2.result()

        self.assertOk(res1)
        self.assertOk(res2)

        built_count = int(has_dep_status(res1, "Building", "basic-slow")) + int(
            has_dep_status(res2, "Building", "basic-slow")
        )
        self.assertEqual(built_count, 1, msg=f"res1={res1!r}\nres2={res2!r}")
        self.assertEqual(len(self.entries("basic-slow")), 1)

        for proj in (proj1, proj2):
            ran = self.mud("run", cwd=proj)
            self.assertOk(ran)
            self.assertEqual(ran.out, "slow=123\n", msg=repr(ran))

    def test_two_builds_in_same_project_both_succeed(self):
        url, _ = self.lib_repo("basic-slow", tag="v1", branch="main")
        proj = self.make_project(
            "conc-same",
            {
                "mud.toml": manifest("same", f'\n[dependencies]\nbasic-slow = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": SLOW_MAIN,
            },
        )
        barrier = threading.Barrier(2)

        def build():
            barrier.wait()
            return self.mud("build", cwd=proj)

        with ThreadPoolExecutor(max_workers=2) as pool:
            f1 = pool.submit(build)
            f2 = pool.submit(build)
            res1, res2 = f1.result(), f2.result()

        self.assertOk(res1)
        self.assertOk(res2)

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "slow=123\n", msg=repr(ran))
