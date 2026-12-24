"""End-to-end interception tests: required find_package, unmapped lookups, store-rejected, NAMES, cycles."""

import subprocess
import unittest
from pathlib import Path

from mudtest import FIXTURES, MudTestCase


def _toml_str(value):
    escaped = str(value).replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def _entry_metas(entries):
    if isinstance(entries, dict):
        items = list(entries.values())
    else:
        items = list(entries)
    metas = []
    for item in items:
        if isinstance(item, dict):
            metas.append(item)
        elif isinstance(item, tuple) and len(item) == 2 and isinstance(item[1], dict):
            metas.append(item[1])
        elif hasattr(item, "meta") and isinstance(item.meta, dict):
            metas.append(item.meta)
        else:
            raise AssertionError(f"unexpected entry shape from self.entries(): {item!r}")
    return metas


def _parse_lock_packages(lock_path):
    text = Path(lock_path).read_text(encoding="utf-8")
    try:
        import tomllib

        return {pkg["name"]: pkg for pkg in tomllib.loads(text).get("package", [])}
    except ImportError:
        packages = {}
        current = None
        for raw_line in text.splitlines():
            line = raw_line.strip()
            if line == "[[package]]":
                current = {}
            elif current is not None and "=" in line:
                key, val = [part.strip() for part in line.split("=", 1)]
                if val.startswith('"') and val.endswith('"'):
                    current[key] = val[1:-1]
                if "name" in current:
                    packages[current["name"]] = current
        return packages


class InterceptFindPackage(MudTestCase):
    def _build_decoy(self, version="1.2.0"):
        env = self.env()
        cmake = env.get("MUD_CMAKE") or "cmake"
        ninja = env.get("MUD_NINJA") or "ninja"
        decoy_build = self.tmp / f"decoy-build-{version}"
        decoy_prefix = self.tmp / f"decoy-prefix-{version}"
        subprocess.run(
            [
                cmake,
                "-S",
                str(FIXTURES / "libs" / "ix-decoy"),
                "-B",
                str(decoy_build),
                "-G",
                "Ninja",
                f"-DCMAKE_MAKE_PROGRAM={ninja}",
                f"-DCMAKE_INSTALL_PREFIX={decoy_prefix}",
                "-DCMAKE_INSTALL_LIBDIR=lib",
                f"-DIX_DECOY_VERSION={version}",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        subprocess.run(
            [cmake, "--build", str(decoy_build)],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        subprocess.run(
            [cmake, "--install", str(decoy_build)],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        return decoy_prefix

    def test_required_find_package_discovers_builds_and_records(self):
        base_url, base_rev = self.lib_repo("ix-base")
        cons_url, cons_rev = self.lib_repo("ix-req-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
            }
        )
        proj = self.make_project(
            "req-proj",
            {
                "mud.toml": (
                    '[package]\nname = "req-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-req-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_req_consumer.hpp"\n'
                    "int main() {\n"
                    "    std::cout << ix_req_value() << '\\n';\n"
                    "    return 0;\n"
                    "}\n"
                ),
            },
        )

        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertStatusLine(build, "Building")

        # ix-base must be built before ix-req-consumer.
        base_pos = build.err.find("Building ix-base")
        cons_pos = build.err.find("Building ix-req-consumer")
        self.assertNotEqual(base_pos, -1, msg=repr(build))
        self.assertNotEqual(cons_pos, -1, msg=repr(build))
        self.assertLess(base_pos, cons_pos, msg=repr(build))

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "301", msg=repr(run))

        # mud.lock records both the direct dependency and the discovered index dependency.
        lock = _parse_lock_packages(proj / "mud.lock")
        self.assertIn("ix-req-consumer", lock)
        self.assertNotIn("version", lock["ix-req-consumer"])
        self.assertIn("ix-base", lock)
        self.assertEqual(lock["ix-base"].get("version"), "1.2.0")

        # Entry metadata for both store entries.
        base_metas = _entry_metas(self.entries("ix-base"))
        self.assertEqual(len(base_metas), 1)
        base_meta = base_metas[0]
        self.assertEqual(base_meta["name"], "ix-base")
        self.assertEqual(base_meta["version"], "1.2.0")
        self.assertRegex(base_meta["key"], r"^[0-9a-f]{64}$")
        self.assertEqual(base_meta["deps"], {})
        self.assertEqual(base_meta["default_targets"], ["IxBase::ix-base"])
        self.assertEqual(base_meta["optional_not_found"], [])
        self.assertEqual(base_meta["pkgconfig_dirs"], [])
        self.assertEqual(len(base_meta["packages"]), 1)
        self.assertEqual(base_meta["packages"][0]["find"], "IxBase")
        self.assertEqual(base_meta["packages"][0]["mode"], "config")
        self.assertFalse(base_meta["packages"][0]["config_dir"].startswith("/"))
        self.assertNotIn("\\", base_meta["packages"][0]["config_dir"])

        cons_metas = _entry_metas(self.entries("ix-req-consumer"))
        self.assertEqual(len(cons_metas), 1)
        cons_meta = cons_metas[0]
        self.assertEqual(cons_meta["name"], "ix-req-consumer")
        self.assertEqual(cons_meta["version"], "")
        self.assertRegex(cons_meta["key"], r"^[0-9a-f]{64}$")
        self.assertEqual(cons_meta["deps"], {"ix-base": base_meta["key"]})
        self.assertEqual(cons_meta["default_targets"], ["IxReqConsumer::ix-req-consumer"])
        # Nested lookup target IxBase::ix-base must be excluded from IxReqConsumer's targets.
        cons_pkg_targets = [
            t["name"] for pkg in cons_meta["packages"] for t in pkg["targets"]
        ]
        self.assertIn("IxReqConsumer::ix-req-consumer", cons_pkg_targets)
        self.assertNotIn("IxBase::ix-base", cons_pkg_targets)

    def test_find_package_lookup_is_case_insensitive(self):
        base_url, base_rev = self.lib_repo("ix-base")
        cons_url, cons_rev = self.lib_repo("ix-req-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["ixbase"],
                },
            }
        )
        proj = self.make_project(
            "case-proj",
            {
                "mud.toml": (
                    '[package]\nname = "case-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-req-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_req_consumer.hpp"\n'
                    "int main() { std::cout << ix_req_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "301", msg=repr(run))

    def test_find_package_lowercase_lookup_against_camelcase_config(self):
        base_url, base_rev = self.lib_repo("ix-base")
        cons_url, cons_rev = self.lib_repo("ix-req-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
            }
        )
        proj = self.make_project(
            "case-config-proj",
            {
                "mud.toml": (
                    '[package]\nname = "case-config-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-req-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)}, '
                    'options = { IX_FIND_NAME = "ixbase" } }\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_req_consumer.hpp"\n'
                    "int main() { std::cout << ix_req_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "301", msg=repr(run))

    def test_find_package_lowercase_lookup_against_uppercase_module_only(self):
        mod_url, mod_rev = self.lib_repo("ix-modonly")
        cons_url, cons_rev = self.lib_repo("ix-modonly-consumer")
        self.registry(
            {
                "ix-modonly": {
                    "version": "1.3.99",
                    "git": mod_url,
                    "rev": mod_rev,
                    "find": ["ZLIB"],
                    "module-only": ["ZLIB"],
                },
            }
        )
        proj = self.make_project(
            "case-modonly-proj",
            {
                "mud.toml": (
                    '[package]\nname = "case-modonly-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-modonly-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)}, '
                    'options = { IX_ZLIB_NAME = "zlib" } }\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_modonly_consumer.hpp"\n'
                    "int main() { std::cout << ix_modonly_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "4202", msg=repr(run))

    def test_required_lookup_maps_to_nothing_and_option_disables_it(self):
        url, rev = self.lib_repo("ix-unmapped-req")
        self.registry({})
        proj = self.make_project(
            "unmapped-proj",
            {
                "mud.toml": (
                    '[package]\nname = "unmapped-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-unmapped-req = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_unmapped_req.hpp"\n'
                    "int main() { std::cout << ix_unmapped_req_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-unmapped-req`", err, msg=repr(failed))
        self.assertIn("IxNoSuchPkg", err, msg=repr(failed))
        self.assertTrue(
            "git" in help_line or "options" in help_line,
            msg=f"help should mention git or options: {help_line!r}\n{failed!r}",
        )
        self.assertEqual(_entry_metas(self.entries("ix-unmapped-req")), [])

        # Switching off the required unknown lookup makes it succeed and records optional_not_found.
        (proj / "mud.toml").write_text(
            '[package]\nname = "unmapped-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-unmapped-req = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            "options = { IX_USE_UNKNOWN = false } }\n",
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "505", msg=repr(run))

        metas = _entry_metas(self.entries("ix-unmapped-req"))
        self.assertEqual(len(metas), 1)
        self.assertIn("IxNoSuchOpt", metas[0]["optional_not_found"])
        self.assertEqual(metas[0]["deps"], {})

    def test_store_rejected_version_never_falls_back_to_decoy(self):
        base_url, base_rev = self.lib_repo("ix-base")
        rej_url, rej_rev = self.lib_repo("ix-store-reject")
        decoy = self._build_decoy(version="9.0.0")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
            }
        )
        # Pass the decoy through the library's own find_package(... PATHS ...) so only the
        # hook's store-rejected handling and stubs prevent fallback to the 9.0.0 decoy.
        proj = self.make_project(
            "store-reject-ver",
            {
                "mud.toml": (
                    '[package]\nname = "store-reject-ver"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-store-reject = {{ git = {_toml_str(rej_url)}, rev = {_toml_str(rej_rev)}, '
                    f"options = {{ IX_DECOY_DIR = {_toml_str(decoy.as_posix())} }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("`ix-store-reject`", err, msg=repr(failed))
        self.assertIn("9.0.0", err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-store-reject")), [])

        # Optional lookup rejected by the store's 1.2.0 copy must write the not-found stub and
        # stay not-found rather than falling back to the 9.0.0 decoy in PATHS.
        opt_proj = self.make_project(
            "store-reject-opt",
            {
                "mud.toml": (
                    '[package]\nname = "store-reject-opt"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-base = "1.2.0"\n'
                    f'ix-store-reject = {{ git = {_toml_str(rej_url)}, rev = {_toml_str(rej_rev)}, '
                    f"options = {{ IX_DECOY_DIR = {_toml_str(decoy.as_posix())}, IX_ASK_OPTIONAL = true }} }}\n"
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_store_reject.hpp"\n'
                    "int main() { std::cout << ix_store_reject_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=opt_proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "0", msg=repr(run))

    def test_store_rejected_missing_component(self):
        base_url, base_rev = self.lib_repo("ix-base")
        rej_url, rej_rev = self.lib_repo("ix-store-reject")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
            }
        )
        proj = self.make_project(
            "store-reject-comp",
            {
                "mud.toml": (
                    '[package]\nname = "store-reject-comp"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-store-reject = {{ git = {_toml_str(rej_url)}, rev = {_toml_str(rej_rev)}, '
                    "options = { IX_ASK_BAD_COMP = true } }\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("`ix-store-reject`", err, msg=repr(failed))
        self.assertIn("nonexistent", err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-store-reject")), [])

    def test_names_lookup_blocks_decoy_on_alternate_names(self):
        url, rev = self.lib_repo("ix-names-lookup")
        decoy = self._build_decoy(version="1.2.0")
        self.registry({})
        # Hand the decoy directly to find_package(... NAMES IxAltOne IxAltTwo PATHS ...) so only
        # the hook's per-name stubs stop CMake from finding IxAltOneConfig.cmake in the decoy.
        proj = self.make_project(
            "names-proj",
            {
                "mud.toml": (
                    '[package]\nname = "names-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-names-lookup = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
                    f"options = {{ IX_DECOY_DIR = {_toml_str(decoy.as_posix())} }} }}\n"
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_names_lookup.hpp"\n'
                    "int main() { std::cout << ix_names_lookup_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "600", msg=repr(run))

        # Required NAMES lookup must fail as an unmapped dependency rather than pick up the decoy.
        (proj / "mud.toml").write_text(
            '[package]\nname = "names-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-names-lookup = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            f"options = {{ IX_DECOY_DIR = {_toml_str(decoy.as_posix())}, IX_NAMES_REQUIRED = true }} }}\n",
            encoding="utf-8",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("`ix-names-lookup`", err, msg=repr(failed))
        self.assertIn("IxPrimary", err, msg=repr(failed))

    def test_names_lookup_is_answered_by_the_package_one_of_them_names(self):
        """Qt Creator's template: find_package(QT NAMES Qt6 Qt5 REQUIRED ...)."""
        base_url, base_rev = self.lib_repo("ix-base")
        self.lib_repo("ix-names-lookup")
        cmake = (self.tmp / "libs" / "ix-names-lookup" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit("ix-names-lookup",
                              {"CMakeLists.txt": cmake.replace("IxAltTwo", "IxBase")})
        url = (self.tmp / "libs" / "ix-names-lookup").as_uri()
        self.registry({"ix-base": {"version": "1.2.0", "git": base_url, "rev": base_rev,
                                   "find": ["IxBase"]}})
        # A library whose lookup is the only thing that says it needs ix-base.
        proj = self.make_project("names-lib", {
            "mud.toml": '[package]\nname = "names-lib"\nversion = "0.1.0"\n\n[dependencies]\n'
                        f"ix-names-lookup = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, "
                        "options = { IX_NAMES_REQUIRED = true } }\n",
            "src/main.cpp": '#include <cstdio>\n#include "ix_names_lookup.hpp"\n'
                            'int main() { std::printf("%d\\n", ix_names_lookup_value()); }\n'})
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "999\n", msg=repr(ran))

        # The project's own, before and after the dependency is added.
        own = self.make_project("names-own", {
            "mud.toml": '[package]\nname = "names-own"\nversion = "0.1.0"\n\n'
                        '[cmake]\nroot = "CMakeLists.txt"\n',
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(names CXX)\n"
                              "find_package(IX NAMES IxNone IxBase REQUIRED)\n"
                              "if(NOT IX_FOUND OR NOT IX_VERSION VERSION_EQUAL 1.2.0)\n"
                              '  message(FATAL_ERROR "IX_VERSION is ${IX_VERSION}")\nendif()\n'
                              "add_executable(names main.cpp)\n"
                              "target_link_libraries(names PRIVATE IxBase::ix-base)\n",
            "main.cpp": '#include <cstdio>\n#include "ix_base.hpp"\n'
                        'int main() { std::printf("%d\\n", ix_base_value()); }\n'})
        failed = self.mud("build", cwd=own)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("requires the CMake package `IX`, which is in the index as `ix-base`",
                      message, msg=repr(failed))
        self.assertIn("mud add ix-base", help_line)
        self.assertOk(self.mud("add", "ix-base", cwd=own))
        ran = self.mud("run", cwd=own)
        self.assertOk(ran)
        self.assertEqual(ran.out, "101\n", msg=repr(ran))
        self.assertNotIn("warning", ran.err, msg=repr(ran))

    def test_a_find_writes_to_the_variable_set_before_it(self):
        """On Linux the hook replaces the find commands in every dependency's configure, and
        everywhere in a project's own."""
        url, rev = self.lib_repo("preset-find")
        self.registry({})
        main = ('#include <cstdio>\n#include "preset_find.hpp"\n'
                'int main() { std::printf("%d\\n", preset_find_parts()); }\n')
        proj = self.make_project("preset", {
            "mud.toml": '[package]\nname = "preset"\nversion = "0.1.0"\n\n[dependencies]\n'
                        f"preset-find = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n",
            "src/main.cpp": main})
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "2\n", msg=repr(ran))

        library = FIXTURES / "libs" / "preset-find"
        files = {path.relative_to(library).as_posix(): path.read_text(encoding="utf-8")
                 for path in library.rglob("*") if path.is_file()}
        files["mud.toml"] = ('[package]\nname = "preset-own"\nversion = "0.1.0"\n\n'
                             '[cmake]\nroot = "CMakeLists.txt"\n')
        files["main.cpp"] = main
        files["CMakeLists.txt"] += ("add_executable(app main.cpp)\n"
                                    "target_link_libraries(app PRIVATE preset_find)\n")
        ran = self.mud("run", cwd=self.make_project("preset-own", files))
        self.assertOk(ran)
        self.assertEqual(ran.out, "2\n", msg=repr(ran))

    def test_required_cycle_is_rejected(self):
        a_url, a_rev = self.lib_repo("ix-cycle-a")
        b_url, b_rev = self.lib_repo("ix-cycle-b")
        self.registry(
            {
                "ix-cycle-a": {
                    "version": "1.0.0",
                    "git": a_url,
                    "rev": a_rev,
                    "find": ["IxCycleA"],
                },
                "ix-cycle-b": {
                    "version": "1.0.0",
                    "git": b_url,
                    "rev": b_rev,
                    "find": ["IxCycleB"],
                },
            }
        )
        proj = self.make_project(
            "req-cycle",
            {
                "mud.toml": (
                    '[package]\nname = "req-cycle"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-cycle-a = "1.0.0"\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("ix-cycle-a", err, msg=repr(failed))
        self.assertIn("ix-cycle-b", err, msg=repr(failed))

    def test_optional_cycle_is_cut_with_warning(self):
        a_url, a_rev = self.lib_repo("ix-cycle-a")
        b_url, b_rev = self.lib_repo("ix-cycle-b")
        self.registry(
            {
                "ix-cycle-a": {
                    "version": "1.0.0",
                    "git": a_url,
                    "rev": a_rev,
                    "find": ["IxCycleA"],
                },
                "ix-cycle-b": {
                    "version": "1.0.0",
                    "git": b_url,
                    "rev": b_rev,
                    "find": ["IxCycleB"],
                    "options": {"IX_CYCLE_OPT": True},
                },
            }
        )
        proj = self.make_project(
            "opt-cycle",
            {
                "mud.toml": (
                    '[package]\nname = "opt-cycle"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-cycle-a = "1.0.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_cycle_a.hpp"\n'
                    "int main() { std::cout << ix_cycle_a_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        warnings = [line for line in build.err.splitlines() if line.startswith("warning: ")]
        self.assertTrue(
            any("ix-cycle-b" in w for w in warnings),
            msg=f"expected cycle-cut warning naming ix-cycle-b\n{build!r}",
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "30", msg=repr(run))

        b_metas = _entry_metas(self.entries("ix-cycle-b"))
        a_metas = _entry_metas(self.entries("ix-cycle-a"))
        self.assertEqual(len(b_metas), 1)
        self.assertEqual(len(a_metas), 1)
        self.assertEqual(b_metas[0]["deps"], {})
        self.assertEqual(a_metas[0]["deps"], {"ix-cycle-b": b_metas[0]["key"]})


if __name__ == "__main__":
    unittest.main()
