"""End-to-end interception tests: module-only, closure order, targets, multi-pkg, shared rejection."""

import unittest

import mudtest
from mudtest import MudTestCase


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


@mudtest.without_dependencies_on_windows
class InterceptPackagesAndTargets(MudTestCase):
    def test_find_setting_maps_custom_cmake_package_name(self):
        base_url, base_rev = self.lib_repo("ix-base")
        cons_url, cons_rev = self.lib_repo("ix-req-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                },
            }
        )
        proj = self.make_project(
            "find-setting-proj",
            {
                "mud.toml": (
                    '[package]\nname = "find-setting-proj"\nversion = "0.1.0"\n\n'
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

        # Without find = ["IxBase"], IxBase maps to nothing.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("IxBase", err, msg=repr(failed))

        # Adding find = ["IxBase"] makes discovery succeed.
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
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "301", msg=repr(run))

    def test_module_only_uses_find_module_and_ignores_broken_config(self):
        mod_url, mod_rev = self.lib_repo("ix-modonly")
        cons_url, cons_rev = self.lib_repo("ix-modonly-consumer")

        # Without module-only, the consumer's Config-mode lookup of ZLIB reaches the broken
        # ZLIBConfig.cmake. (ix-modonly itself builds: target discovery records that config as
        # broken and answers ZLIB in Module mode, interception.md "Target discovery".)
        self.registry(
            {
                "ix-modonly": {
                    "version": "1.3.99",
                    "git": mod_url,
                    "rev": mod_rev,
                    "find": ["ZLIB"],
                },
            }
        )
        proj_fail = self.make_project(
            "modonly-fail",
            {
                "mud.toml": (
                    '[package]\nname = "modonly-fail"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-modonly-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)}, '
                    "options = { IX_FORCE_CONFIG = true } }\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        failed = self.mud("build", cwd=proj_fail)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed)

        # With module-only = ["ZLIB"], FindZLIB.cmake answers from the store prefix
        # under both CMAKE_FIND_PACKAGE_PREFER_CONFIG and explicit CONFIG mode.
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
            "modonly-ok",
            {
                "mud.toml": (
                    '[package]\nname = "modonly-ok"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-modonly-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)}, '
                    "options = { IX_FORCE_CONFIG = true } }\n"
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

        # Also succeeds when the consumer uses default mode with CMAKE_FIND_PACKAGE_PREFER_CONFIG=ON.
        proj_prefer = self.make_project(
            "modonly-prefer-cfg",
            {
                "mud.toml": (
                    '[package]\nname = "modonly-prefer-cfg"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-modonly-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_modonly_consumer.hpp"\n'
                    "int main() { std::cout << ix_modonly_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run_prefer = self.mud("run", cwd=proj_prefer)
        self.assertOk(run_prefer)
        self.assertEqual(run_prefer.out.strip(), "4202", msg=repr(run_prefer))

        # One entry without module-only and one with it: module-only is in the build key
        # (store.md). Both answer ZLIB in Module mode.
        mod_metas = _entry_metas(self.entries("ix-modonly"))
        self.assertEqual(len(mod_metas), 2)
        for meta in mod_metas:
            zlib_pkgs = [p for p in meta["packages"] if p["find"] == "ZLIB"]
            self.assertEqual(len(zlib_pkgs), 1, msg=repr(meta))
            self.assertEqual(zlib_pkgs[0]["mode"], "module")
            self.assertEqual(zlib_pkgs[0]["config_dir"], "")
            target_names = [t["name"] for t in zlib_pkgs[0]["targets"]]
            self.assertIn("ZLIB::ZLIB", target_names)
            self.assertEqual(meta["default_targets"], ["ZLIB::ZLIB"])

    def test_installed_package_requiring_closure_loaded_first(self):
        base_url, base_rev = self.lib_repo("ix-base")
        mid_url, mid_rev = self.lib_repo("ix-needs-closure")
        top_url, top_rev = self.lib_repo("ix-closure-top")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
                "ix-needs-closure": {
                    "version": "1.0.0",
                    "git": mid_url,
                    "rev": mid_rev,
                    "find": ["IxNeedsClosure"],
                },
            }
        )
        proj = self.make_project(
            "closure-proj",
            {
                "mud.toml": (
                    '[package]\nname = "closure-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-closure-top = {{ git = {_toml_str(top_url)}, rev = {_toml_str(top_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_closure_top.hpp"\n'
                    "int main() { std::cout << ix_closure_top_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "611", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        mid_metas = _entry_metas(self.entries("ix-needs-closure"))
        top_metas = _entry_metas(self.entries("ix-closure-top"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(mid_metas), 1)
        self.assertEqual(len(top_metas), 1)
        self.assertEqual(mid_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})
        self.assertEqual(top_metas[0]["deps"].get("ix-needs-closure"), mid_metas[0]["key"])

    def test_ambiguous_targets_requires_targets_setting_without_rebuilding(self):
        url, rev = self.lib_repo("ix-ambig-targets")
        self.registry({})
        proj = self.make_project(
            "ambig-proj",
            {
                "mud.toml": (
                    '[package]\nname = "ambig-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-ambig-targets = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_ambig.hpp"\n'
                    "int main() { std::cout << ix_ambig_alpha() << '\\n'; return 0; }\n"
                ),
            },
        )

        # Default-target rule cannot choose between IxAmbig::alpha and IxAmbig::beta.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-ambig-targets`", err, msg=repr(failed))
        self.assertIn("IxAmbig::alpha", err, msg=repr(failed))
        self.assertIn("IxAmbig::beta", err, msg=repr(failed))
        self.assertIn("targets =", help_line, msg=repr(failed))

        # The store entry was built and records default_targets = [].
        metas = _entry_metas(self.entries("ix-ambig-targets"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["default_targets"], [])
        first_key = metas[0]["key"]

        # Selecting targets = ["IxAmbig::alpha"] links without rebuilding the store entry.
        (proj / "mud.toml").write_text(
            '[package]\nname = "ambig-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-ambig-targets = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            'targets = ["IxAmbig::alpha"] }\n',
            encoding="utf-8",
        )
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertNotIn("Building ix-ambig-targets", build.err, msg=repr(build))
        metas_after = _entry_metas(self.entries("ix-ambig-targets"))
        self.assertEqual(len(metas_after), 1)
        self.assertEqual(metas_after[0]["key"], first_key)

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "701", msg=repr(run))

        # Unknown target name in targets is rejected and lists exported targets.
        (proj / "mud.toml").write_text(
            '[package]\nname = "ambig-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-ambig-targets = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            'targets = ["IxAmbig::does_not_exist"] }\n',
            encoding="utf-8",
        )
        bad_target = self.mud("build", cwd=proj)
        self.assertExit(bad_target, 1)
        err2, help2 = self.assertErrorFormat(bad_target, require_help=True)
        self.assertIn("`ix-ambig-targets`", err2, msg=repr(bad_target))
        self.assertIn("IxAmbig::alpha", err2, msg=repr(bad_target))
        self.assertIn("IxAmbig::beta", err2, msg=repr(bad_target))
        self.assertIn("targets =", help2, msg=repr(bad_target))

    def test_multi_package_export_alias_discovery_and_default_target_rule_3(self):
        url, rev = self.lib_repo("ix-multi-pkg")
        self.registry({})
        proj = self.make_project(
            "multi-pkg-proj",
            {
                "mud.toml": (
                    '[package]\nname = "multi-pkg-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-multi-pkg = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_multi_pkg.hpp"\n'
                    "int main() { std::cout << ix_multi_core_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        # With package name ix-multi-pkg and no find setting, rule 3 must not pick
        # either IxMultiCore::IxMultiCore or IxMultiExtra::IxMultiExtra.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed, require_help=True)

        metas = _entry_metas(self.entries("ix-multi-pkg"))
        self.assertEqual(len(metas), 1)
        meta = metas[0]
        self.assertEqual(meta["default_targets"], [])
        pkgs_by_name = {p["find"]: p for p in meta["packages"]}
        self.assertEqual(set(pkgs_by_name.keys()), {"IxMultiCore", "IxMultiExtra"})
        self.assertEqual(pkgs_by_name["IxMultiCore"]["mode"], "config")
        self.assertEqual(pkgs_by_name["IxMultiExtra"]["mode"], "config")

        # ALIAS target IxMultiCore::IxMultiCore must be discovered with alias_of.
        core_targets = {t["name"]: t for t in pkgs_by_name["IxMultiCore"]["targets"]}
        self.assertIn("IxMultiCore::core_impl", core_targets)
        self.assertIn("IxMultiCore::IxMultiCore", core_targets)
        self.assertEqual(
            core_targets["IxMultiCore::IxMultiCore"].get("alias_of"),
            "IxMultiCore::core_impl",
            msg=repr(core_targets),
        )

        # Setting find = ["IxMultiCore"] allows rule 3 to select IxMultiCore::IxMultiCore.
        (proj / "mud.toml").write_text(
            '[package]\nname = "multi-pkg-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-multi-pkg = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            'find = ["IxMultiCore"] }\n',
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "801", msg=repr(run))

        metas2 = _entry_metas(self.entries("ix-multi-pkg"))
        chosen = [m for m in metas2 if m["default_targets"] == ["IxMultiCore::IxMultiCore"]]
        self.assertEqual(len(chosen), 1, msg=repr(metas2))

    def test_broken_config_recorded_and_does_not_hide_good_package(self):
        url, rev = self.lib_repo("ix-broken-config")
        self.registry({})
        proj = self.make_project(
            "broken-cfg-proj",
            {
                "mud.toml": (
                    '[package]\nname = "broken-cfg-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-broken-config = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_good.hpp"\n'
                    "int main() { std::cout << ix_good_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "850", msg=repr(run))

        metas = _entry_metas(self.entries("ix-broken-config"))
        self.assertEqual(len(metas), 1)
        meta = metas[0]
        self.assertEqual([p["find"] for p in meta["packages"]], ["IxGood"])
        self.assertEqual(meta["default_targets"], ["IxGood::ix-good"])
        self.assertTrue(meta["broken_configs"], msg=repr(meta))
        self.assertIn("IxBroken", str(meta["broken_configs"]))

    def test_default_target_rule_2_ignores_executables(self):
        url, rev = self.lib_repo("ix-lib-and-exe")
        self.registry({})
        proj = self.make_project(
            "lib-and-exe-proj",
            {
                "mud.toml": (
                    '[package]\nname = "lib-and-exe-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-lib-and-exe = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_lib_and_exe.hpp"\n'
                    "int main() { std::cout << ix_lib_and_exe_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "920", msg=repr(run))

        metas = _entry_metas(self.entries("ix-lib-and-exe"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["default_targets"], ["IxLibAndExe::core"])

    def test_find_variables_setting(self):
        url, rev = self.lib_repo("ix-find-vars")
        self.registry({})
        proj = self.make_project(
            "find-vars-proj",
            {
                "mud.toml": (
                    '[package]\nname = "find-vars-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-find-vars = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_find_vars.hpp"\n'
                    "int main() { std::cout << ix_find_vars_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed)

        (proj / "mud.toml").write_text(
            '[package]\nname = "find-vars-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-find-vars = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            'find-variables = { IX_MAGIC_FIND_VAR = "enabled" } }\n',
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "901", msg=repr(run))

    def test_subdir_setting(self):
        url, rev = self.lib_repo("ix-subdir")
        self.registry({})
        proj = self.make_project(
            "subdir-proj",
            {
                "mud.toml": (
                    '[package]\nname = "subdir-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-subdir = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_subdir.hpp"\n'
                    "int main() { std::cout << ix_subdir_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-subdir`", err, msg=repr(failed))
        self.assertIn("no CMakeLists.txt", err, msg=repr(failed))
        self.assertIn("subdir", help_line, msg=repr(failed))

        (proj / "mud.toml").write_text(
            '[package]\nname = "subdir-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-subdir = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, subdir = "cmake" }}\n',
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "902", msg=repr(run))

    def test_no_install_rules_rejected(self):
        url, rev = self.lib_repo("ix-no-install")
        self.registry({})
        proj = self.make_project(
            "no-install-proj",
            {
                "mud.toml": (
                    '[package]\nname = "no-install-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-no-install = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed)
        self.assertIn("`ix-no-install`", err, msg=repr(failed))
        self.assertIn("installs", err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-no-install")), [])

    def test_no_cmake_package_gets_a_generated_one(self):
        # Headers and one static library: mud writes the package (test_deps_generated.py).
        url, rev = self.lib_repo("ix-no-cmake-pkg")
        self.registry({})
        proj = self.make_project(
            "no-cmake-pkg-proj",
            {
                "mud.toml": (
                    '[package]\nname = "no-cmake-pkg-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-no-cmake-pkg = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        self.assertOk(self.mud("build", cwd=proj))
        [meta] = _entry_metas(self.entries("ix-no-cmake-pkg"))
        self.assertEqual(meta["generated"]["from"], "library")
        self.assertEqual(meta["default_targets"], ["ix-no-cmake-pkg::ix-no-cmake-pkg"])

    def test_forced_shared_library_rejected_and_accepted_with_option(self):
        url, rev = self.lib_repo("ix-forced-shared")
        self.registry({})
        proj = self.make_project(
            "shared-reject-proj",
            {
                "mud.toml": (
                    '[package]\nname = "shared-reject-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-forced-shared = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_forced_shared.hpp"\n'
                    "int main() { std::cout << ix_forced_shared_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-forced-shared`", err, msg=repr(failed))
        self.assertIn("ix_forced_shared", err, msg=repr(failed))
        self.assertTrue(
            ".dylib" in err or ".so" in err or ".dll" in err,
            msg=f"expected shared library file name in error: {err!r}\n{failed!r}",
        )
        self.assertEqual(_entry_metas(self.entries("ix-forced-shared")), [])

        # Setting the library's own static option makes it succeed.
        (proj / "mud.toml").write_text(
            '[package]\nname = "shared-reject-proj"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-forced-shared = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            "options = { IX_BUILD_SHARED = false } }\n",
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "950", msg=repr(run))

        metas = _entry_metas(self.entries("ix-forced-shared"))
        self.assertEqual(len(metas), 1)
        targets = [t for pkg in metas[0]["packages"] for t in pkg["targets"]]
        self.assertTrue(
            any(
                t["name"] == "IxForcedShared::ix_forced_shared"
                and t["type"] == "STATIC_LIBRARY"
                for t in targets
            ),
            msg=repr(metas[0]),
        )


if __name__ == "__main__":
    unittest.main()
