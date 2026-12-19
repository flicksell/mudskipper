"""End-to-end tests for [dev-dependencies], per-dependency manifest settings,
manifest overrides over index entries, and manifest dependency validation."""

import sys
import tomllib
from pathlib import Path

from mudtest import MudTestCase


def manifest(name="demo", rest="", cpp=20):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = {cpp}\n{rest}'


def index_entry(name, version, *, git=None, tag=None, rev=None, url=None, sha256=None, **settings):
    """The keys of an index file, as MudTestCase.registry takes them."""
    entry = {"name": name, "version": version}
    if git is not None:
        entry["git"] = git
        if tag is not None:
            entry["tag"] = tag
        entry["rev"] = rev
    if url is not None:
        entry["url"] = url
        entry["sha256"] = sha256
    for key, val in settings.items():
        entry[key.replace("_", "-")] = val
    return entry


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


class DevDependenciesTest(MudTestCase):
    """manifest.md: [dev-dependencies] link into tests and into nothing else."""

    def test_dev_dependencies_reach_tests_only(self):
        leaf_url, _ = self.lib_repo("basic-leaf", tag="v1", branch="main")
        dev_url, _ = self.lib_repo("basic-dev", tag="v1", branch="main")
        proj = self.make_project(
            "dev-deps",
            {
                "mud.toml": manifest(
                    "app",
                    (
                        "\n[dependencies]\n"
                        f'basic-leaf = {{ git = "{leaf_url}", tag = "v1" }}\n'
                        "\n[dev-dependencies]\n"
                        f'basic-dev = {{ git = "{dev_url}", tag = "v1" }}\n'
                    ),
                ),
                "include/app/app.hpp": "#pragma once\nint app_val();\n",
                "src/app.cpp": '#include "app/app.hpp"\n#include "basic_leaf.hpp"\nint app_val() { return basic_leaf_value() + 1; }\n',
                "src/main.cpp": '#include <cstdio>\n#include "app/app.hpp"\nint main() { std::printf("%d\\n", app_val()); return 0; }\n',
                "tests/uses_dev.cpp": (
                    '#include "app/app.hpp"\n'
                    '#include "basic_dev.hpp"\n'
                    "int main() { return (app_val() == 43 && basic_dev_value() == 900) ? 0 : 1; }\n"
                ),
            },
        )

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "43\n", msg=repr(ran))

        tested = self.mud("test", cwd=proj)
        self.assertOk(tested)
        self.assertIn("100% tests passed", tested.out, msg=repr(tested))

        # Both [dependencies] and [dev-dependencies] appear in mud.lock.
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('name = "basic-leaf"', lock)
        self.assertIn('name = "basic-dev"', lock)

        # Executable must NOT see the dev-dependency header.
        orig_main = (proj / "src" / "main.cpp").read_text(encoding="utf-8")
        (proj / "src" / "main.cpp").write_text(
            '#include "basic_dev.hpp"\nint main() { return basic_dev_value(); }\n',
            encoding="utf-8",
        )
        res_exe = self.mud("build", cwd=proj)
        self.assertExit(res_exe, 1)
        self.assertErrorFormat(res_exe)
        (proj / "src" / "main.cpp").write_text(orig_main, encoding="utf-8")

        # Library must NOT see the dev-dependency header either.
        (proj / "src" / "app.cpp").write_text(
            '#include "app/app.hpp"\n#include "basic_dev.hpp"\nint app_val() { return basic_dev_value(); }\n',
            encoding="utf-8",
        )
        res_lib = self.mud("build", cwd=proj)
        self.assertExit(res_lib, 1)
        self.assertErrorFormat(res_lib)


class DependencySettingsTest(MudTestCase):
    """manifest.md: options, targets, cpp, subdir, find, find-variables and module-only."""

    def test_options_setting_of_every_type(self):
        url, _ = self.lib_repo("basic-opts", tag="v1", branch="main")
        main_cpp = (
            '#include <cstdio>\n'
            '#include "basic_opts.hpp"\n'
            'int main() { std::printf("%d,%d,%s\\n", basic_opts_flag(), basic_opts_num(), basic_opts_label()); return 0; }\n'
        )
        cases = [
            (
                "on",
                '{ BASIC_FLAG = true, BASIC_NUM = 17, BASIC_LABEL = "two words" }',
                "1,17,two words\n",
            ),
            (
                "off",
                '{ BASIC_FLAG = false, BASIC_NUM = 3, BASIC_LABEL = "off" }',
                "0,3,off\n",
            ),
        ]
        for label, opts, expected in cases:
            with self.subTest(case=label):
                proj = self.make_project(
                    f"opts-{label}",
                    {
                        "mud.toml": manifest(
                            "opts_app",
                            f'\n[dependencies]\nbasic-opts = {{ git = "{url}", tag = "v1", options = {opts} }}\n',
                        ),
                        "src/main.cpp": main_cpp,
                    },
                )
                res = self.mud("run", cwd=proj)
                self.assertOk(res)
                self.assertEqual(res.out, expected, msg=repr(res))

    def test_targets_setting_selects_targets_and_shares_store_entry(self):
        url, _ = self.lib_repo("basic-multi", tag="v1", branch="main")

        proj_a = self.make_project(
            "multi-a",
            {
                "mud.toml": manifest(
                    "multi_a",
                    f'\n[dependencies]\nbasic-multi = {{ git = "{url}", tag = "v1", targets = ["basic-multi::alpha_part"] }}\n',
                ),
                "src/main.cpp": '#include <cstdio>\n#include "basic_multi.hpp"\nint main() { std::printf("%d\\n", basic_multi_alpha()); return 0; }\n',
            },
        )
        res_a = self.mud("run", cwd=proj_a)
        self.assertOk(res_a)
        self.assertEqual(res_a.out, "10\n", msg=repr(res_a))

        # Selecting another target reuses the exact same store entry (targets is not in the build key).
        proj_b = self.make_project(
            "multi-b",
            {
                "mud.toml": manifest(
                    "multi_b",
                    f'\n[dependencies]\nbasic-multi = {{ git = "{url}", tag = "v1", targets = ["basic-multi::beta_part"] }}\n',
                ),
                "src/main.cpp": '#include <cstdio>\n#include "basic_multi.hpp"\nint main() { std::printf("%d\\n", basic_multi_beta()); return 0; }\n',
            },
        )
        res_b = self.mud("run", cwd=proj_b)
        self.assertOk(res_b)
        self.assertEqual(res_b.out, "20\n", msg=repr(res_b))
        self.assertFalse(has_dep_status(res_b, "Building", "basic-multi"), msg=repr(res_b))

        proj_both = self.make_project(
            "multi-both",
            {
                "mud.toml": manifest(
                    "multi_both",
                    (
                        "\n[dependencies]\n"
                        f'basic-multi = {{ git = "{url}", tag = "v1", targets = ["basic-multi::alpha_part", "basic-multi::beta_part"] }}\n'
                    ),
                ),
                "src/main.cpp": (
                    '#include <cstdio>\n'
                    '#include "basic_multi.hpp"\n'
                    'int main() { std::printf("%d\\n", basic_multi_alpha() + basic_multi_beta()); return 0; }\n'
                ),
            },
        )
        res_both = self.mud("run", cwd=proj_both)
        self.assertOk(res_both)
        self.assertEqual(res_both.out, "30\n", msg=repr(res_both))
        self.assertEqual(len(self.entries("basic-multi")), 1)

    def test_cpp_setting_builds_dependency_with_requested_standard(self):
        url, _ = self.lib_repo("basic-cpp", tag="v1", branch="main")
        main_cpp = '#include <cstdio>\n#include "basic_cpp.hpp"\nint main() { std::printf("%d\\n", basic_cpp_std()); return 0; }\n'

        proj_default = self.make_project(
            "cpp-default",
            {
                "mud.toml": manifest(
                    "cpp_default",
                    f'\n[dependencies]\nbasic-cpp = {{ git = "{url}", tag = "v1" }}\n',
                    cpp=20,
                ),
                "src/main.cpp": main_cpp,
            },
        )
        res_20 = self.mud("run", cwd=proj_default)
        self.assertOk(res_20)
        self.assertEqual(res_20.out, "20\n", msg=repr(res_20))

        proj_17 = self.make_project(
            "cpp-17",
            {
                "mud.toml": manifest(
                    "cpp_17",
                    f'\n[dependencies]\nbasic-cpp = {{ git = "{url}", tag = "v1", cpp = 17 }}\n',
                    cpp=20,
                ),
                "src/main.cpp": main_cpp,
            },
        )
        res_17 = self.mud("run", cwd=proj_17)
        self.assertOk(res_17)
        self.assertEqual(res_17.out, "17\n", msg=repr(res_17))
        self.assertEqual(len(self.entries("basic-cpp")), 2)

    def test_subdir_setting_required_and_works(self):
        url, _ = self.lib_repo("basic-subdir", tag="v1", branch="main")
        main_cpp = '#include <cstdio>\n#include "basic_subdir.hpp"\nint main() { std::printf("%d\\n", basic_subdir_value()); return 0; }\n'

        proj = self.make_project(
            "subdir",
            {
                "mud.toml": manifest("sub_app", f'\n[dependencies]\nbasic-subdir = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": main_cpp,
            },
        )
        fail = self.mud("build", cwd=proj)
        self.assertExit(fail, 1)
        err_line, help_line = self.assertErrorFormat(fail, require_help=True)
        self.assertIn("`basic-subdir`", err_line, msg=repr(fail))
        self.assertIn("no CMakeLists.txt", err_line, msg=repr(fail))
        self.assertIn("subdir", help_line, msg=repr(fail))

        (proj / "mud.toml").write_text(
            manifest("sub_app", f'\n[dependencies]\nbasic-subdir = {{ git = "{url}", tag = "v1", subdir = "sub" }}\n'),
            encoding="utf-8",
        )
        ok = self.mud("run", cwd=proj)
        self.assertOk(ok)
        self.assertEqual(ok.out, "55\n", msg=repr(ok))

    def test_find_setting_required_and_works(self):
        # basic-find installs the CMake package `custompkg`. Its config file is found without
        # any setting (interception.md, "Target discovery"); what `find` adds is the name
        # map: another library's find_package(custompkg) means basic-find only with it.
        url, _ = self.lib_repo("basic-find", tag="v1", branch="main")
        user_url, _ = self.lib_repo("basic-find-user", tag="v1", branch="main")
        main_cpp = (
            '#include <cstdio>\n#include "basic_find_user.hpp"\n'
            'int main() { std::printf("%d\\n", basic_find_user_value()); return 0; }\n'
        )

        def deps(find):
            return (
                "\n[dependencies]\n"
                f'basic-find = {{ git = "{url}", tag = "v1"{find} }}\n'
                f'basic-find-user = {{ git = "{user_url}", tag = "v1" }}\n'
            )

        proj = self.make_project(
            "find-setting",
            {"mud.toml": manifest("find_app", deps("")), "src/main.cpp": main_cpp},
        )
        fail = self.mud("build", cwd=proj)
        self.assertExit(fail, 1)
        err_line, _ = self.assertErrorFormat(fail)
        self.assertIn("`basic-find-user`", err_line, msg=repr(fail))
        self.assertIn("custompkg", err_line, msg=repr(fail))

        (proj / "mud.toml").write_text(
            manifest("find_app", deps(', find = ["custompkg"]')), encoding="utf-8"
        )
        ok = self.mud("run", cwd=proj)
        self.assertOk(ok)
        self.assertEqual(ok.out, "1066\n", msg=repr(ok))

    def test_find_variables_setting_required_and_works(self):
        url, _ = self.lib_repo("basic-findvars", tag="v1", branch="main")
        main_cpp = (
            '#include <cstdio>\n'
            '#include "basic_findvars.hpp"\n'
            'int main() { std::printf("%d\\n", basic_findvars_value()); return 0; }\n'
        )
        proj = self.make_project(
            "findvars",
            {
                "mud.toml": manifest("fv_app", f'\n[dependencies]\nbasic-findvars = {{ git = "{url}", tag = "v1" }}\n'),
                "src/main.cpp": main_cpp,
            },
        )
        fail = self.mud("build", cwd=proj)
        self.assertExit(fail, 1)
        self.assertErrorFormat(fail)

        (proj / "mud.toml").write_text(
            manifest(
                "fv_app",
                (
                    "\n[dependencies.basic-findvars]\n"
                    f'git = "{url}"\n'
                    'tag = "v1"\n'
                    'find-variables = { BASIC_FV_ENABLE = true, BASIC_FV_NAME = "ready", BASIC_FV_COUNT = 3 }\n'
                ),
            ),
            encoding="utf-8",
        )
        ok = self.mud("run", cwd=proj)
        self.assertOk(ok)
        self.assertEqual(ok.out, "77\n", msg=repr(ok))

    def test_module_only_setting_required_and_uses_module_mode(self):
        url, _ = self.lib_repo("basic-modonly", tag="v1", branch="main")
        main_cpp = (
            '#include <cstdio>\n'
            '#include "zlib.h"\n'
            'int main() { std::printf("%d\\n", basic_modonly_value()); return 0; }\n'
        )
        # Without module-only, a Config-mode lookup of ZLIB reaches the broken
        # ZLIBConfig.cmake the library installs. (Target discovery records that config as
        # broken and answers ZLIB in Module mode either way: interception.md.)
        proj = self.make_project(
            "modonly",
            {
                "mud.toml": manifest(
                    "mod_app",
                    f'\n[dependencies]\nbasic-modonly = {{ git = "{url}", tag = "v1", find = ["ZLIB"] }}\n',
                ),
                "src/main.cpp": main_cpp,
                "build.cmake": "find_package(ZLIB CONFIG REQUIRED)\n",
            },
        )
        fail = self.mud("build", cwd=proj)
        self.assertExit(fail, 1)
        self.assertErrorFormat(fail)

        (proj / "mud.toml").write_text(
            manifest(
                "mod_app",
                (
                    "\n[dependencies]\n"
                    f'basic-modonly = {{ git = "{url}", tag = "v1", find = ["ZLIB"], module-only = ["ZLIB"] }}\n'
                ),
            ),
            encoding="utf-8",
        )
        ok = self.mud("run", cwd=proj)
        self.assertOk(ok)
        self.assertEqual(ok.out, "88\n", msg=repr(ok))

        mud_home = Path(self.env()["MUD_HOME"])
        entries = unpack_entries(self.entries("basic-modonly"), mud_home, "basic-modonly")
        # One entry per build: `module-only` is part of the build key (store.md).
        self.assertEqual(len(entries), 2)
        for _, meta in entries:
            self.assertTrue(
                any(pkg.get("find") == "ZLIB" and pkg.get("mode") == "module" for pkg in meta.get("packages", [])),
                msg=repr(meta),
            )


class IndexOverrideTest(MudTestCase):
    """index.md: how a manifest entry combines with and overrides an index entry."""

    def test_manifest_merges_tables_replaces_scalars_and_ignores_empty_overrides(self):
        opts_url, opts_rev = self.lib_repo("basic-opts", tag="v1", branch="main")
        fv_url, fv_rev = self.lib_repo("basic-findvars", tag="v1", branch="main")
        sub_url, sub_rev = self.lib_repo("basic-subdir", tag="v1", branch="main")
        multi_url, multi_rev = self.lib_repo("basic-multi", tag="v1", branch="main")

        self.registry(
            {
                "basic-opts": index_entry(
                    "basic-opts",
                    "1.0.0",
                    git=opts_url,
                    tag="v1",
                    rev=opts_rev,
                    options={"BASIC_FLAG": True, "BASIC_NUM": 10, "BASIC_LABEL": "from-index"},
                ),
                "basic-findvars": index_entry(
                    "basic-findvars",
                    "1.0.0",
                    git=fv_url,
                    tag="v1",
                    rev=fv_rev,
                    find_variables={"BASIC_FV_ENABLE": True, "BASIC_FV_NAME": "wrong", "BASIC_FV_COUNT": 3},
                ),
                "basic-subdir": index_entry(
                    "basic-subdir",
                    "1.0.0",
                    git=sub_url,
                    tag="v1",
                    rev=sub_rev,
                    subdir="sub",
                ),
                "basic-multi": index_entry(
                    "basic-multi",
                    "1.0.0",
                    git=multi_url,
                    tag="v1",
                    rev=multi_rev,
                    targets=["basic-multi::alpha_part"],
                ),
            }
        )

        proj = self.make_project(
            "idx-override",
            {
                "mud.toml": manifest(
                    "override_app",
                    (
                        "\n[dependencies]\n"
                        'basic-opts = { options = { BASIC_NUM = 42 } }\n'
                        'basic-findvars = { version = "1.0", find-variables = { BASIC_FV_NAME = "ready" } }\n'
                        'basic-subdir = { version = "1.0", subdir = "" }\n'
                        'basic-multi = { version = "1.0", targets = [] }\n'
                    ),
                ),
                "src/main.cpp": (
                    '#include <cstdio>\n'
                    '#include "basic_opts.hpp"\n'
                    '#include "basic_findvars.hpp"\n'
                    '#include "basic_subdir.hpp"\n'
                    '#include "basic_multi.hpp"\n'
                    "int main() {\n"
                    '  std::printf("%d,%d,%s|%d|%d|%d\\n",\n'
                    "    basic_opts_flag(), basic_opts_num(), basic_opts_label(),\n"
                    "    basic_findvars_value(), basic_subdir_value(), basic_multi_alpha());\n"
                    "  return 0;\n"
                    "}\n"
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "1,42,from-index|77|55|10\n", msg=repr(res))

        # Source came from the index, so every entry keeps its index version in mud.lock.
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        packages = tomllib.loads(lock)["package"]
        self.assertEqual([p.get("version") for p in packages], ["1.0.0"] * 4, msg=lock)
        # Each records the index entry its settings came from (lockfile.md, "Index entries").
        self.assertTrue(all(p["entry"].startswith(f'name = "{p["name"]}"') for p in packages), lock)

        # A non-empty targets list in the manifest replaces the index's targets.
        (proj / "mud.toml").write_text(
            manifest(
                "override_app",
                '\n[dependencies]\nbasic-multi = { version = "1.0", targets = ["basic-multi::beta_part"] }\n',
            ),
            encoding="utf-8",
        )
        (proj / "src" / "main.cpp").write_text(
            '#include <cstdio>\n#include "basic_multi.hpp"\nint main() { std::printf("%d\\n", basic_multi_beta()); return 0; }\n',
            encoding="utf-8",
        )
        res2 = self.mud("run", cwd=proj)
        self.assertOk(res2)
        self.assertEqual(res2.out, "20\n", msg=repr(res2))

    def test_manifest_source_override_inherits_index_settings_and_has_no_lock_version(self):
        opts_url, rev1 = self.lib_repo("basic-opts", tag="v1", branch="main")
        rev2 = self.lib_commit(
            "basic-opts",
            {
                "src/basic_opts.cpp": (
                    '#include "basic_opts.hpp"\n'
                    '#include "basic_opts_cfg.hpp"\n'
                    "int basic_opts_flag() { return BASIC_FLAG_VAL; }\n"
                    "int basic_opts_num() { return BASIC_NUM_VAL + 100; }\n"
                    "const char* basic_opts_label() { return BASIC_LABEL_VAL; }\n"
                )
            },
        )
        self.registry(
            {
                "basic-opts": index_entry(
                    "basic-opts",
                    "1.0.0",
                    git=opts_url,
                    tag="v1",
                    rev=rev1,
                    options={"BASIC_FLAG": True, "BASIC_NUM": 25, "BASIC_LABEL": "idx"},
                )
            }
        )
        proj = self.make_project(
            "src-override",
            {
                "mud.toml": manifest(
                    "fork_app",
                    f'\n[dependencies]\nbasic-opts = {{ git = "{opts_url}", branch = "main" }}\n',
                ),
                "src/main.cpp": (
                    '#include <cstdio>\n'
                    '#include "basic_opts.hpp"\n'
                    'int main() { std::printf("%d,%d,%s\\n", basic_opts_flag(), basic_opts_num(), basic_opts_label()); return 0; }\n'
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        # Uses rev2 (+100) while inheriting the index's options (1, 25, "idx").
        self.assertEqual(res.out, "1,125,idx\n", msg=repr(res))

        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn(f'source = "git+{opts_url}?branch=main#{rev2}"', lock)
        [package] = tomllib.loads(lock)["package"]
        self.assertNotIn("version", package, msg=lock)
        # Its settings are the index's, so it records the index's entry.
        self.assertIn("BASIC_NUM", package["entry"], msg=lock)

    def test_manifest_find_overrides_index_cmake_package_name(self):
        leaf_url, leaf_rev = self.lib_repo("basic-leaf", tag="v1", branch="main")
        mid_url, mid_rev = self.lib_repo("basic-mid", tag="v1", branch="main")
        alt_url, _ = self.lib_repo("basic-leaf-alt", tag="v1", branch="main")
        self.registry(
            {
                "basic-leaf": index_entry("basic-leaf", "1.0.0", git=leaf_url, tag="v1", rev=leaf_rev),
                "basic-mid": index_entry("basic-mid", "1.0.0", git=mid_url, tag="v1", rev=mid_rev),
            }
        )
        proj = self.make_project(
            "find-override",
            {
                "mud.toml": manifest(
                    "find_override",
                    (
                        "\n[dependencies]\n"
                        'basic-mid = "1.0"\n'
                        f'my-leaf = {{ git = "{alt_url}", tag = "v1", find = ["basic-leaf"] }}\n'
                    ),
                ),
                "src/main.cpp": '#include <cstdio>\n#include "basic_mid.hpp"\nint main() { std::printf("mid=%d\\n", basic_mid_value()); return 0; }\n',
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "mid=877\n", msg=repr(res))


class ManifestDependencyValidationTest(MudTestCase):
    """manifest.md & index.md: invalid dependency declarations exit 2 before building."""

    def test_invalid_dependency_declarations_exit_2(self):
        url_a, rev_a = self.lib_repo("basic-leaf", tag="v1", branch="main")
        url_b, _ = self.lib_repo("basic-dev", tag="v1", branch="main")
        arch_url, arch_sha = self.lib_archive("basic-leaf")

        cases = {
            "git-and-url": f'[dependencies]\ndep = {{ git = "{url_a}", url = "{arch_url}", sha256 = "{arch_sha}" }}\n',
            "version-and-git": f'[dependencies]\ndep = {{ version = "1.0", git = "{url_a}" }}\n',
            "version-and-url": f'[dependencies]\ndep = {{ version = "1.0", url = "{arch_url}", sha256 = "{arch_sha}" }}\n',
            "tag-without-git": '[dependencies]\ndep = { tag = "v1" }\n',
            "branch-without-git": '[dependencies]\ndep = { branch = "main" }\n',
            "rev-without-git": f'[dependencies]\ndep = {{ rev = "{rev_a}" }}\n',
            "sha256-without-url": f'[dependencies]\ndep = {{ sha256 = "{arch_sha}" }}\n',
            "url-without-sha256": f'[dependencies]\ndep = {{ url = "{arch_url}" }}\n',
            "tag-and-branch": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", branch = "main" }}\n',
            "tag-and-rev": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", rev = "{rev_a}" }}\n',
            "branch-and-rev": f'[dependencies]\ndep = {{ git = "{url_a}", branch = "main", rev = "{rev_a}" }}\n',
            "short-rev": f'[dependencies]\ndep = {{ git = "{url_a}", rev = "deadbeef" }}\n',
            "both-tables": (
                f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1" }}\n'
                f'[dev-dependencies]\ndep = {{ git = "{url_a}", tag = "v1" }}\n'
            ),
            "duplicate-cmake-name": (
                f'[dependencies]\nfirst = {{ git = "{url_a}", tag = "v1", find = ["SamePkg"] }}\n'
                f'second = {{ git = "{url_b}", tag = "v1", find = ["samepkg"] }}\n'
            ),
            "module-only-not-listed": (
                f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", module-only = ["Other"] }}\n'
            ),
            "genex-in-targets": (
                f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", targets = ["$<TARGET_FILE:x>"] }}\n'
            ),
            "bad-option-name": (
                f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", options = {{ "1BAD" = true }} }}\n'
            ),
            "subdir-escape": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", subdir = "../out" }}\n',
            "subdir-backslash": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", subdir = "a\\\\b" }}\n',
            "subdir-absolute": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", subdir = "/abs" }}\n',
        }
        for label, table in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(
                    f"invalid-{label}",
                    {"mud.toml": manifest("bad", "\n" + table), "src/main.cpp": "int main() { return 0; }\n"},
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertEqual([p.name for p in (proj / ".mud").iterdir()], ["lock"])

        # Reserved keys reject with "not supported yet".
        reserved = {
            "path": '[dependencies]\ndep = { path = "../local" }\n',
            "features": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", features = ["a"] }}\n',
            "default-features": f'[dependencies]\ndep = {{ git = "{url_a}", tag = "v1", default-features = false }}\n',
        }
        for label, table in reserved.items():
            with self.subTest(reserved=label):
                proj = self.make_project(
                    f"reserved-{label}",
                    {"mud.toml": manifest("res", "\n" + table), "src/main.cpp": "int main() { return 0; }\n"},
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertIn("not supported yet", res.err, msg=repr(res))


class SystemTablesTest(MudTestCase):
    """index.md, "Settings by system": an entry's [linux], [macos] and [windows] tables."""

    def test_the_host_systems_table_applies_and_only_it_is_in_the_key(self):
        host = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")
        other = "linux" if host != "linux" else "windows"
        url, rev = self.lib_repo("basic-opts", tag="v1", branch="main")

        def write_index(other_num):
            systems = {
                name: {"options": {"BASIC_NUM": 99, "BASIC_LABEL": name}}
                for name in ("linux", "macos", "windows")
            }
            systems[host] = {"options": {"BASIC_FLAG": {"unset": True}, "BASIC_LABEL": host}}
            systems[other]["options"]["BASIC_NUM"] = other_num
            self.registry(
                {
                    "basic-opts": index_entry(
                        "basic-opts",
                        "1.0.0",
                        git=url,
                        tag="v1",
                        rev=rev,
                        options={"BASIC_FLAG": True, "BASIC_NUM": 10, "BASIC_LABEL": "top"},
                        **systems,
                    )
                }
            )

        write_index(99)
        proj = self.make_project(
            "system-tables",
            {
                "mud.toml": manifest("sys_app", '\n[dependencies]\nbasic-opts = "1"\n'),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    '#include "basic_opts.hpp"\n'
                    "int main() {\n"
                    '  std::printf("%d,%d,%s\\n", basic_opts_flag(), basic_opts_num(), basic_opts_label());\n'
                    "  return 0;\n"
                    "}\n"
                ),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        # The host's table unsets BASIC_FLAG (its default is OFF) and sets the label; the
        # others' BASIC_NUM = 99 is not applied.
        self.assertEqual(res.out, f"0,10,{host}\n", msg=repr(res))
        self.assertEqual(len(self.entries("basic-opts")), 1)

        # Another system's table changed: the same key, so the same entry.
        write_index(7)
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, f"0,10,{host}\n", msg=repr(res))
        self.assertEqual(len(self.entries("basic-opts")), 1)

        # A manifest entry's table for the host is laid over the index entry's settings there.
        (proj / "mud.toml").write_text(
            manifest(
                "sys_app",
                f'\n[dependencies.basic-opts]\nversion = "1"\n[dependencies.basic-opts.{host}]\n'
                "options = { BASIC_NUM = 5 }\n",
            ),
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, f"0,5,{host}\n", msg=repr(res))
        self.assertEqual(len(self.entries("basic-opts")), 2)
