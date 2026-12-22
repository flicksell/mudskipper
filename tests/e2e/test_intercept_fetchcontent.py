"""End-to-end interception tests: FetchContent_MakeAvailable, aliases, unmapped URL, vendor."""

import unittest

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


class InterceptFetchContent(MudTestCase):
    def test_fetchcontent_by_git_url_from_store_single_copy_and_short_alias(self):
        base_url, base_rev = self.lib_repo("ix-base")
        fc_url, fc_rev = self.lib_repo("ix-fc-consumer")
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
            "fc-store-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fc-store-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-consumer = {{ git = {_toml_str(fc_url)}, rev = {_toml_str(fc_rev)} }}\n'
                    'ix-base = "1.2.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_base.hpp"\n'
                    '#include "ix_fc_consumer.hpp"\n'
                    "int main() {\n"
                    "    bool single_copy = (ix_fc_base_addr() == ix_base_instance_addr());\n"
                    '    std::cout << ix_fc_value() << " " << (single_copy ? "single" : "dup") << "\\n";\n'
                    "    return 0;\n"
                    "}\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "501 single", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        fc_metas = _entry_metas(self.entries("ix-fc-consumer"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(fc_metas), 1)
        self.assertEqual(fc_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})
        self.assertEqual(fc_metas[0]["vendored"], [])

    def test_short_names_take_properties(self):
        # slang: set_property and target_compile_options on the short name of a target that
        # FetchContent_MakeAvailable got from the store, as on the library's own target.
        base_url, base_rev = self.lib_repo("ix-base")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                    "aliases": {"ixbase_legacy": "IxBase::ix-base"},
                },
            }
        )
        proj = self.make_project(
            "fc-short-props",
            {
                "mud.toml": (
                    '[package]\nname = "fc-short-props"\nversion = "0.1.0"\n\n'
                    '[cmake]\nroot = "CMakeLists.txt"\n\n'
                    '[dependencies]\nix-base = "1.2.0"\n'
                ),
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(repro LANGUAGES CXX)\n"
                    "include(FetchContent)\n"
                    f"FetchContent_Declare(ixbase GIT_REPOSITORY {base_url} GIT_TAG v1)\n"
                    "FetchContent_MakeAvailable(ixbase)\n"
                    "set_property(TARGET ix-base PROPERTY INTERFACE_COMPILE_DEFINITIONS)\n"
                    "set_property(TARGET ix-base APPEND PROPERTY INTERFACE_COMPILE_DEFINITIONS SHORT=7)\n"
                    "target_compile_options(ix-base INTERFACE -DOPTION=5)\n"
                    "set_target_properties(ixbase_legacy PROPERTIES INTERFACE_COMPILE_DEFINITIONS LEGACY=3)\n"
                    "add_executable(app main.cpp)\n"
                    "target_link_libraries(app PRIVATE ix-base ixbase_legacy)\n"
                ),
                "main.cpp": (
                    "#include <cstdio>\n"
                    '#include "ix_base.hpp"\n'
                    'int main() { std::printf("%d\\n", ix_base_value() + SHORT + OPTION + LEGACY); }\n'
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "116\n", msg=repr(run))

    def test_find_package_answer_defines_the_aliases_a_project_links(self):
        # drogon: find_package(jsoncpp CONFIG), then a link of `jsoncpp_lib`, the name of
        # jsoncpp's shared build; the store's copy is static. The entry's `aliases` say which
        # target the name means, here and in a directory below the one that looked it up.
        base_url, base_rev = self.lib_repo("ix-base")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                    "aliases": {"ixbase_shared": "IxBase::ix-base"},
                },
            }
        )
        proj = self.make_project(
            "fp-alias-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fp-alias-proj"\nversion = "0.1.0"\n\n'
                    '[cmake]\nroot = "CMakeLists.txt"\n\n'
                    '[dependencies]\nix-base = "1.2.0"\n'
                ),
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(repro LANGUAGES CXX)\n"
                    "find_package(IxBase CONFIG REQUIRED)\n"
                    "add_library(core STATIC core.cpp)\n"
                    "target_link_libraries(core PUBLIC ixbase_shared)\n"
                    "add_subdirectory(app)\n"
                ),
                "core.cpp": (
                    '#include "ix_base.hpp"\n'
                    "int core_value() { return ix_base_value() + 1; }\n"
                ),
                "app/CMakeLists.txt": (
                    "add_executable(app main.cpp)\n"
                    "target_link_libraries(app PRIVATE core ixbase_shared)\n"
                ),
                "app/main.cpp": (
                    "#include <cstdio>\n"
                    '#include "ix_base.hpp"\n'
                    "int core_value();\n"
                    'int main() { std::printf("%d\\n", core_value() + ix_base_value()); }\n'
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "203\n", msg=repr(run))

    def test_an_alias_never_takes_a_name_the_project_gives_a_target_of_its_own(self):
        # azerothcore looks ZLIB up and then makes a target `zlib` of its own; the zlib entry's
        # aliases have `zlib`. In either order the project's target is the one linked.
        base_url, base_rev = self.lib_repo("ix-base")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                    "aliases": {"ixbase_shared": "IxBase::ix-base"},
                },
            }
        )
        main = (
            "#include <cstdio>\n"
            '#include "ix_base.hpp"\n'
            "#ifndef OWN_TARGET\n"
            "#error the alias was linked, not the project's own target\n"
            "#endif\n"
            'int main() { std::printf("%d\\n", OWN_TARGET + ix_base_value()); }\n'
        )
        own = (
            "add_library(ixbase_shared INTERFACE)\n"
            "target_compile_definitions(ixbase_shared INTERFACE OWN_TARGET=1)\n"
            "target_link_libraries(ixbase_shared INTERFACE IxBase::ix-base)\n"
        )
        for order, body in (
            ("after", "find_package(IxBase CONFIG REQUIRED)\n" + own),
            ("before", "add_subdirectory(own)\nfind_package(IxBase CONFIG REQUIRED)\n"),
        ):
            with self.subTest(order=order):
                files = {
                    "mud.toml": (
                        f'[package]\nname = "own-{order}"\nversion = "0.1.0"\n\n'
                        '[cmake]\nroot = "CMakeLists.txt"\n\n'
                        '[dependencies]\nix-base = "1.2.0"\n'
                    ),
                    "CMakeLists.txt": (
                        "cmake_minimum_required(VERSION 3.20)\n"
                        "project(repro LANGUAGES CXX)\n"
                        + body
                        + "add_executable(app main.cpp)\n"
                        "target_link_libraries(app PRIVATE ixbase_shared)\n"
                    ),
                    "main.cpp": main,
                }
                if order == "before":
                    files["own/CMakeLists.txt"] = (
                        "find_package(IxBase CONFIG REQUIRED GLOBAL)\n" + own
                    )
                proj = self.make_project(f"own-{order}", files)
                run = self.mud("run", cwd=proj)
                self.assertOk(run)
                self.assertEqual(run.out, "102\n", msg=repr(run))

    def test_a_find_modules_own_target_is_not_given_a_short_name_that_links_it(self):
        # curl's FindZstd, answered from the store in curl's configure, makes CURL::zstd link the
        # plain name `zstd`; `zstd` must not become a name for CURL::zstd, a cycle in which
        # curl's own walk of the link graph never ends.
        base_url, base_rev = self.lib_repo("ix-base")
        alpha_url, _ = self.lib_repo("alpha")
        original = (self.tmp / "libs" / "alpha" / "CMakeLists.txt").read_text(encoding="utf-8")
        alpha_rev = self.lib_commit(
            "alpha",
            {
                "cmake/FindIxBase.cmake": (
                    "find_path(IXB_INCLUDE ix_base.hpp)\n"
                    "find_library(IXB_LIBRARY ix-base)\n"
                    "get_filename_component(IXB_DIR \"${IXB_LIBRARY}\" DIRECTORY)\n"
                    "include(FindPackageHandleStandardArgs)\n"
                    "find_package_handle_standard_args(IxBase REQUIRED_VARS IXB_LIBRARY IXB_INCLUDE)\n"
                    "add_library(Own::ix-base INTERFACE IMPORTED)\n"
                    "set_target_properties(Own::ix-base PROPERTIES\n"
                    "  INTERFACE_LINK_DIRECTORIES \"${IXB_DIR}\"\n"
                    "  INTERFACE_LINK_LIBRARIES ix-base)\n"
                ),
                "CMakeLists.txt": original.replace(
                    "include(GNUInstallDirs)\n",
                    "include(GNUInstallDirs)\n"
                    'list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")\n'
                    "find_package(IxBase REQUIRED)\n"
                    "if(TARGET ix-base)\n"
                    "  get_target_property(links ix-base INTERFACE_LINK_LIBRARIES)\n"
                    '  if(links STREQUAL "Own::ix-base")\n'
                    '    message(FATAL_ERROR "ix-base names Own::ix-base, which links ix-base")\n'
                    "  endif()\n"
                    "endif()\n",
                ),
            },
        )
        self.registry(
            {"ix-base": {"version": "1.2.0", "git": base_url, "rev": base_rev, "find": ["IxBase"]}}
        )
        proj = self.make_project(
            "own-module-proj",
            {
                "mud.toml": (
                    '[package]\nname = "own-module-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f"alpha = {{ git = {_toml_str(alpha_url)}, rev = {_toml_str(alpha_rev)} }}\n"
                ),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    "#include <alpha/alpha.h>\n"
                    'int main() { std::printf("%d\\n", alpha_value()); }\n'
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "11\n", msg=repr(run))

    def test_fetchcontent_namespaced_target_and_url_normalisation(self):
        base_url, base_rev = self.lib_repo("ix-base")
        fc_url, fc_rev = self.lib_repo("ix-fc-consumer")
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
            "fc-norm-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fc-norm-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-consumer = {{ git = {_toml_str(fc_url)}, rev = {_toml_str(fc_rev)}, '
                    f'options = {{ IX_FC_USE_SHORT_ALIAS = false, IX_FC_URL = {_toml_str(base_url + ".git")} }} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_fc_consumer.hpp"\n'
                    "int main() { std::cout << ix_fc_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "501", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        fc_metas = _entry_metas(self.entries("ix-fc-consumer"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(fc_metas), 1)
        self.assertEqual(fc_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})

    def test_fetchcontent_by_archive_url(self):
        arch_url, arch_sha = self.lib_archive("ix-base")
        fc_url, fc_rev = self.lib_repo("ix-fc-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "url": arch_url,
                    "sha256": arch_sha,
                    "find": ["IxBase"],
                },
            }
        )
        proj = self.make_project(
            "fc-archive-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fc-archive-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-consumer = {{ git = {_toml_str(fc_url)}, rev = {_toml_str(fc_rev)}, '
                    f'options = {{ IX_FC_BY_ARCHIVE_URL = true, IX_FC_URL = {_toml_str(arch_url)} }} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_fc_consumer.hpp"\n'
                    "int main() { std::cout << ix_fc_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "501", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        fc_metas = _entry_metas(self.entries("ix-fc-consumer"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(fc_metas), 1)
        self.assertEqual(fc_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})

    def test_fetchcontent_aliases_setting_required_and_not_in_build_key(self):
        base_url, base_rev = self.lib_repo("ix-base")
        fc_url, fc_rev = self.lib_repo("ix-fc-consumer")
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
            "fc-alias-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fc-alias-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-consumer = {{ git = {_toml_str(fc_url)}, rev = {_toml_str(fc_rev)}, '
                    "options = { IX_FC_USE_CUSTOM_ALIAS = true } }\n"
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_fc_consumer.hpp"\n'
                    "int main() { std::cout << ix_fc_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        # Without aliases, ixbase_legacy does not exist.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertErrorFormat(failed)

        # Adding aliases on ix-base makes ixbase_legacy resolve without rebuilding ix-base.
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                    "aliases": {"ixbase_legacy": "IxBase::ix-base"},
                },
            }
        )
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertNotIn("Building ix-base", build.err, msg=repr(build))
        self.assertEqual(len(_entry_metas(self.entries("ix-base"))), 1)

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "501", msg=repr(run))

    def test_fetchcontent_tells_entries_that_share_a_repository_apart_by_tag(self):
        base_url, base_rev = self.lib_repo("ix-base", tag="c-1")
        self._git(self.tmp / "libs" / "ix-base", "tag", "cpp-1")
        fc_url, fc_rev = self.lib_repo("ix-fc-consumer")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "tag": "c-1",
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
                "ix-other": {
                    "version": "1.0.0",
                    "git": base_url,
                    "tag": "cpp-1",
                    "rev": base_rev,
                    "find": ["IxOther"],
                },
            }
        )

        def project(name, tag):
            return self.make_project(
                name,
                {
                    "mud.toml": (
                        f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                        "[dependencies]\n"
                        f"ix-fc-consumer = {{ git = {_toml_str(fc_url)}, rev = {_toml_str(fc_rev)}, "
                        f"options = {{ IX_FC_TAG = {_toml_str(tag)} }} }}\n"
                    ),
                    "src/main.cpp": (
                        "#include <iostream>\n"
                        '#include "ix_fc_consumer.hpp"\n'
                        "int main() { std::cout << ix_fc_value() << '\\n'; return 0; }\n"
                    ),
                },
            )

        run = self.mud("run", cwd=project("fc-shared-proj", "c-1"))
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "501", msg=repr(run))
        fc_metas = _entry_metas(self.entries("ix-fc-consumer"))
        self.assertEqual(list(fc_metas[0]["deps"]), ["ix-base"])
        self.assertEqual(_entry_metas(self.entries("ix-other")), [])

        # A tag that starts like neither entry's, and a name that is neither's.
        failed = self.mud("build", cwd=project("fc-shared-none", "v1"))
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-fc-consumer`", err, msg=repr(failed))
        self.assertIn("`ix-base` and `ix-other` share", err, msg=repr(failed))
        self.assertIn("`c-` for `ix-base`", help_line, msg=repr(failed))

    def test_fetchcontent_unmapped_url_fails_even_when_name_matches_known_package(self):
        base_url, base_rev = self.lib_repo("ix-base")
        unmapped_url, unmapped_rev = self.lib_repo("ix-fc-unmapped")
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
            "fc-unmapped-proj",
            {
                "mud.toml": (
                    '[package]\nname = "fc-unmapped-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-unmapped = {{ git = {_toml_str(unmapped_url)}, rev = {_toml_str(unmapped_rev)} }}\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-fc-unmapped`", err, msg=repr(failed))
        self.assertIn("ix-base", err, msg=repr(failed))
        self.assertIn("https://example.invalid/unrelated/not-ix-base.git", err, msg=repr(failed))
        self.assertIn("vendor", help_line, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-fc-unmapped")), [])

    def test_fetchcontent_vendor_git_source_and_metadata(self):
        payload_url, payload_rev = self.lib_repo("ix-vendored-payload")
        vendor_url, vendor_rev = self.lib_repo("ix-fc-vendor")
        self.registry({})
        proj = self.make_project(
            "fc-vendor-git",
            {
                "mud.toml": (
                    '[package]\nname = "fc-vendor-git"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-fc-vendor = {{ git = {_toml_str(vendor_url)}, rev = {_toml_str(vendor_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_fc_vendor.hpp"\n'
                    "int main() { std::cout << ix_fc_vendor_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        # Without vendor, the unmapped FetchContent request fails with help mentioning vendor.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-fc-vendor`", err, msg=repr(failed))
        self.assertIn("ix_vendored_payload", err, msg=repr(failed))
        self.assertIn("vendor", help_line, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-fc-vendor")), [])

        # With vendor pinned by git + rev, it builds from the pinned source.
        (proj / "mud.toml").write_text(
            '[package]\nname = "fc-vendor-git"\nversion = "0.1.0"\n\n'
            "[dependencies.ix-fc-vendor]\n"
            f"git = {_toml_str(vendor_url)}\n"
            f"rev = {_toml_str(vendor_rev)}\n\n"
            "[dependencies.ix-fc-vendor.vendor]\n"
            f'ix_vendored_payload = {{ git = {_toml_str(payload_url)}, rev = {_toml_str(payload_rev)} }}\n',
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "889", msg=repr(run))

        metas = _entry_metas(self.entries("ix-fc-vendor"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["deps"], {})
        self.assertTrue(metas[0]["vendored"], msg=f"expected non-empty vendored metadata: {metas[0]!r}")
        self.assertIn("ix_vendored_payload", str(metas[0]["vendored"]))

    def test_fetchcontent_vendor_archive_source(self):
        payload_url, payload_sha = self.lib_archive("ix-vendored-payload")
        vendor_url, vendor_rev = self.lib_repo("ix-fc-vendor")
        self.registry({})
        proj = self.make_project(
            "fc-vendor-arch",
            {
                "mud.toml": (
                    '[package]\nname = "fc-vendor-arch"\nversion = "0.1.0"\n\n'
                    "[dependencies.ix-fc-vendor]\n"
                    f"git = {_toml_str(vendor_url)}\n"
                    f"rev = {_toml_str(vendor_rev)}\n\n"
                    "[dependencies.ix-fc-vendor.vendor]\n"
                    f'ix_vendored_payload = {{ url = {_toml_str(payload_url)}, sha256 = {_toml_str(payload_sha)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_fc_vendor.hpp"\n'
                    "int main() { std::cout << ix_fc_vendor_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "889", msg=repr(run))

        metas = _entry_metas(self.entries("ix-fc-vendor"))
        self.assertEqual(len(metas), 1)
        self.assertTrue(metas[0]["vendored"], msg=f"expected non-empty vendored metadata: {metas[0]!r}")


if __name__ == "__main__":
    unittest.main()
