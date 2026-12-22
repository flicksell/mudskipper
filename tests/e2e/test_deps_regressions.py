"""End-to-end regressions of the dependency engine: recorded resolutions shared by projects in one
MUD_HOME, what a build leaves under <home>/build, and its error messages."""

import json
import shutil
import sys

from mudtest import MudTestCase


def _toml_str(value):
    return json.dumps(str(value))


def _manifest(name, dependencies, dev_dependencies=""):
    text = f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\n{dependencies}'
    if dev_dependencies:
        text += f"\n[dev-dependencies]\n{dev_dependencies}"
    return text


MAIN = "int main() { return 0; }\n"


class DepsRegressionTests(MudTestCase):
    def _cycle_registry(self):
        a_url, a_rev = self.lib_repo("ix-cycle-a")
        b_url, b_rev = self.lib_repo("ix-cycle-b")
        self.registry(
            {
                "ix-cycle-a": {"version": "1.0.0", "git": a_url, "rev": a_rev, "find": ["IxCycleA"]},
                "ix-cycle-b": {
                    "version": "1.0.0",
                    "git": b_url,
                    "rev": b_rev,
                    "find": ["IxCycleB"],
                    "options": {"IX_CYCLE_OPT": True},
                },
            }
        )

    def test_a_recorded_resolution_does_not_reenter_a_package_being_resolved(self):
        self._cycle_registry()
        # Records ix-cycle-b -> [ix-cycle-a]: ix-cycle-a looks ix-cycle-b up optionally and is
        # not offered it (a dev dependency is no root name), then ix-cycle-b gets ix-cycle-a.
        other = self.make_project(
            "records-b",
            {
                "mud.toml": _manifest(
                    "records_b",
                    'ix-cycle-a = { version = "1.0.0", options = { IX_CYCLE_OPT = true } }\n',
                    'ix-cycle-b = "1.0.0"\n',
                ),
                "src/main.cpp": MAIN,
            },
        )
        self.assertOk(self.mud("build", cwd=other))
        self.assertTrue(list((self.home / "resolved").glob("ix-cycle-b-*.json")))

        # The optional cycle that builds in a clean home builds here too.
        proj = self.make_project(
            "opt-cycle",
            {"mud.toml": _manifest("opt_cycle", 'ix-cycle-a = "1.0.0"\n'), "src/main.cpp": MAIN},
        )
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertNotIn("dependency cycle", build.err, msg=repr(build))

        # Records that name each other, with nothing in the store, end too.
        shutil.rmtree(self.home / "store")
        again = self.mud("build", cwd=proj)
        self.assertOk(again)

    def _optional_registry(self):
        consumer_url, consumer_rev = self.lib_repo("ix-opt-consumer")
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        self.registry(
            {
                "ix-opt-consumer": {
                    "version": "1.0.0",
                    "git": consumer_url,
                    "rev": consumer_rev,
                    "find": ["IxOptConsumer"],
                },
                "ix-opt-dep": {"version": "1.0.0", "git": dep_url, "rev": dep_rev, "find": ["IxOptDep"]},
            }
        )

    def test_an_optional_lookup_an_entry_makes_required_brings_its_dependency(self):
        # minizip-ng looks zlib up QUIET; its entry makes the lookup required with
        # CMAKE_REQUIRE_FIND_PACKAGE_ZLIB, and the dependency is built first, without a guess.
        self._optional_registry()
        registry = self.tmp / "registry" / "ix-opt-consumer.toml"
        registry.write_text(
            registry.read_text(encoding="utf-8")
            + "options = { CMAKE_REQUIRE_FIND_PACKAGE_IxOptDep = true }\n",
            encoding="utf-8",
        )
        proj = self.make_project(
            "required-by-option",
            {
                "mud.toml": _manifest("required_by_option", 'ix-opt-consumer = "1.0.0"\n'),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    'int main() { std::printf("%d\\n", ix_opt_consumer_value()); }\n'
                ),
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "1077\n", msg=repr(ran))
        self.assertNotIn("guess", ran.err, msg=repr(ran))
        [consumer] = self.entries("ix-opt-consumer")
        self.assertIn("ix-opt-dep", consumer.meta["deps"])

    def test_a_recorded_resolution_does_not_give_an_optional_dependency_to_another_project(self):
        self._optional_registry()
        first = self.make_project(
            "names-both",
            {
                "mud.toml": _manifest(
                    "names_both", 'ix-opt-consumer = "1.0.0"\nix-opt-dep = "1.0.0"\n'
                ),
                "src/main.cpp": MAIN,
            },
        )
        self.assertOk(self.mud("build", cwd=first))
        # A pass that added a package leaves no log behind.
        self.assertEqual(sorted((self.home / "build").glob("*.log")), [])

        # A changed option rebuilds ix-opt-dep, and ix-opt-consumer from its recorded set.
        (first / "mud.toml").write_text(
            _manifest(
                "names_both",
                'ix-opt-consumer = "1.0.0"\n'
                'ix-opt-dep = { version = "1.0.0", options = { IX_UNUSED_OPTION = "1" } }\n',
            ),
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=first))

        second = self.make_project(
            "names-consumer",
            {"mud.toml": _manifest("names_consumer", 'ix-opt-consumer = "1.0.0"\n'), "src/main.cpp": MAIN},
        )
        build = self.mud("build", cwd=second)
        self.assertOk(build)
        self.assertNotIn("ix-opt-dep", (second / "mud.lock").read_text(encoding="utf-8"))
        consumers = [entry.meta for entry in self.entries("ix-opt-consumer")]
        self.assertIn({}, [meta["deps"] for meta in consumers], msg=repr(consumers))

    def test_a_failed_build_with_submodules_says_so_and_verbose_output_is_logged(self):
        url, _ = self.lib_repo("basic-fail-build")
        rev = self.lib_commit(
            "basic-fail-build",
            {".gitmodules": '[submodule "x"]\n\tpath = x\n\turl = https://example.invalid/x\n'},
        )
        proj = self.make_project(
            "fail-build",
            {
                "mud.toml": _manifest(
                    "fail_build", f"basic-fail-build = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n"
                ),
                "src/main.cpp": MAIN,
            },
        )
        failed = self.mud("-v", "build", cwd=proj)
        self.assertExit(failed, 1)
        err_line, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("building `basic-fail-build`", err_line, msg=repr(failed))
        self.assertIn("submodules", help_line, msg=repr(failed))
        self.assertIn("BASIC_BUILD_FAIL_MARKER", failed.err, msg=repr(failed))
        logs = list((self.home / "build").glob("basic-fail-build-*.log"))
        self.assertEqual(len(logs), 1, msg=repr(logs))
        self.assertIn(str(logs[0]), help_line)
        self.assertIn("BASIC_BUILD_FAIL_MARKER", logs[0].read_text(encoding="utf-8"))

    def test_an_invalid_registry_is_reported_without_dependencies(self):
        proj = self.make_project("no-deps", {"mud.toml": _manifest("no_deps", ""), "src/main.cpp": MAIN})
        env = self.env()
        env["MUD_REGISTRY"] = str(self.tmp / "no-such-registry")
        failed = self.mud("build", cwd=proj, env=env)
        self.assertExit(failed, 1)
        err_line, _ = self.assertErrorFormat(failed)
        self.assertIn("MUD_REGISTRY", err_line, msg=repr(failed))

    def test_a_find_that_drops_an_inherited_module_only_name_is_a_manifest_error(self):
        url, rev = self.lib_repo("ix-modonly")
        self.registry(
            {
                "ix-modonly": {
                    "version": "1.0.0",
                    "git": url,
                    "rev": rev,
                    "find": ["IxModOnly", "IxModOnlyLegacy"],
                    "module-only": ["IxModOnlyLegacy"],
                }
            }
        )
        proj = self.make_project(
            "modonly",
            {
                "mud.toml": _manifest(
                    "modonly", 'ix-modonly = { version = "1.0.0", find = ["IxModOnly"] }\n'
                ),
                "src/main.cpp": MAIN,
            },
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 2)
        err_line, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("mud.toml", err_line, msg=repr(failed))
        self.assertIn("IxModOnlyLegacy", err_line, msg=repr(failed))

    def test_a_second_config_file_leaves_the_name_to_the_package_that_owns_it(self):
        multi_url, multi_rev = self.lib_repo("ix-multi-pkg")
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        self.registry({})
        proj = self.make_project(
            "second-config",
            {
                "mud.toml": _manifest(
                    "second_config",
                    f"ix-multi-pkg = {{ git = {_toml_str(multi_url)}, rev = {_toml_str(multi_rev)}, "
                    'find = ["IxMultiCore"] }\n'
                    f"ix-opt-dep = {{ git = {_toml_str(dep_url)}, rev = {_toml_str(dep_rev)}, "
                    'find = ["IxOptDep", "IxMultiExtra"] }\n',
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_multi_pkg.hpp"\n'
                    "int main() { std::cout << ix_multi_core_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertNotIn("twice", build.err, msg=repr(build))

    def test_a_dependency_builds_with_cc_and_cxx_set_to_bare_names(self):
        # CI sets CC and CXX. On macOS the bare names are launchers in /usr/bin, and the real
        # compiler's own headers must not be taken for something picked up from the machine.
        # On Windows the bare name is MSVC's cl, found on the PATH of the developer prompt.
        url, _ = self.lib_repo("alpha")
        proj = self.make_project(
            "bare-names",
            {
                "mud.toml": _manifest("bare_names", f"alpha = {{ git = {_toml_str(url)}, tag = \"v1\" }}\n"),
                "src/main.cpp": MAIN,
            },
        )
        env = self.env()
        env["CC"] = "cl" if sys.platform == "win32" else "cc"
        env["CXX"] = "cl" if sys.platform == "win32" else "c++"
        self.assertOk(self.mud("build", cwd=proj, env=env))

    def test_stale_cmake_cache_is_dropped_after_failed_configure(self):
        url, _ = self.lib_repo("alpha")
        rev1 = self.lib_commit("alpha", {"include/alpha/tag.h": "#define ALPHA_TAG 1\n"})
        rev2 = self.lib_commit("alpha", {"include/alpha/tag.h": "#define ALPHA_TAG 2\n"})

        cmakelists = (
            "cmake_minimum_required(VERSION 3.20)\n"
            "project(stale_cache CXX)\n"
            "find_package(alpha CONFIG REQUIRED)\n"
            "find_path(ALPHA_TAG_DIR alpha/tag.h REQUIRED)\n"
            'if(FAIL_CONFIGURE)\n'
            '  message(FATAL_ERROR "fail after find_path")\n'
            "endif()\n"
            "add_executable(stale_cache main.cpp)\n"
            'target_include_directories(stale_cache PRIVATE "${ALPHA_TAG_DIR}")\n'
            "target_link_libraries(stale_cache PRIVATE alpha::alpha)\n"
        )
        main_cpp = (
            "#include <cstdio>\n"
            '#include "alpha/tag.h"\n'
            'int main() { std::printf("tag=%d\\n", ALPHA_TAG); }\n'
        )
        def toml_for(rev, fail=False):
            opts = "\noptions = { FAIL_CONFIGURE = true }\n" if fail else "\n"
            return (
                '[package]\nname = "stale_cache"\nversion = "0.1.0"\n\n'
                f'[cmake]\nroot = "CMakeLists.txt"{opts}\n'
                "[dependencies]\n"
                f"alpha = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n"
            )

        proj = self.make_project(
            "stale-cache",
            {"CMakeLists.txt": cmakelists, "main.cpp": main_cpp, "mud.toml": toml_for(rev1)},
        )
        r1 = self.mud("run", cwd=proj)
        self.assertOk(r1)
        self.assertEqual(r1.out, "tag=1\n", msg=repr(r1))

        # Switch to v2 whose configure writes v2's prefix into CMakeCache.txt and then fails.
        (proj / "mud.toml").write_text(toml_for(rev2, fail=True), encoding="utf-8")
        r2 = self.mud("build", cwd=proj)
        self.assertExit(r2, 1)

        # Switch back to v1: the stale cache from v2 must be dropped so v1's header is used.
        (proj / "mud.toml").write_text(toml_for(rev1), encoding="utf-8")
        r3 = self.mud("run", cwd=proj)
        self.assertOk(r3)
        self.assertEqual(r3.out, "tag=1\n", msg=repr(r3))


if __name__ == "__main__":
    import unittest

    unittest.main()
