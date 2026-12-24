"""End-to-end tests: packages mud writes for entries that define no target, unusable targets the
probe catches, and refusals a later pass undid."""

import json
import os
import subprocess
import sys
import unittest

import mudtest
from mudtest import MudTestCase


def _toml_str(value):
    escaped = str(value).replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def _main(header, call):
    return (
        "#include <iostream>\n"
        f'#include "{header}"\n'
        f"int main() {{ std::cout << {call} << '\\n'; return 0; }}\n"
    )


class DepsGenerated(MudTestCase):
    def project(self, label, dep_line, header, call):
        return self.make_project(
            label,
            {
                "mud.toml": (
                    f'[package]\nname = "{label}"\nversion = "0.1.0"\n\n'
                    f"[dependencies]\n{dep_line}\n"
                ),
                "src/main.cpp": _main(header, call),
            },
        )

    def only_meta(self, name):
        entries = self.entries(name)
        self.assertEqual(len(entries), 1, msg=repr(entries))
        return entries[0].meta

    def test_package_from_pc_files(self):
        url, rev = self.lib_repo("gen-pc-only")
        self.registry({})
        dep = f"gen-pc-only = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}"

        # Two generated targets and neither named after the package: a root needs `targets`.
        failed = self.mud("build", cwd=self.project("pc-none", dep + " }", "gen_pc.hpp", "1"))
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("gen-pc-only::gen-pc-a", err, msg=repr(failed))
        self.assertIn("gen-pc-only::gen-pc-b", err, msg=repr(failed))

        proj = self.project(
            "pc-b", dep + ', targets = ["gen-pc-only::gen-pc-b"] }', "gen_pc.hpp", "gen_pc_b_value()"
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "42", msg=repr(run))

        meta = self.only_meta("gen-pc-only")
        self.assertEqual(
            meta["generated"],
            {
                "find": "gen-pc-only",
                "from": "pkg-config",
                "files": ["lib/pkgconfig/gen-pc-a.pc", "lib/pkgconfig/gen-pc-b.pc"],
            },
        )
        [package] = meta["packages"]
        self.assertEqual(package["config_dir"], "lib/cmake/mud-generated")
        self.assertEqual(
            [t["name"] for t in package["targets"]],
            ["gen-pc-only::gen-pc-a", "gen-pc-only::gen-pc-b"],
        )
        self.assertEqual(meta["broken_configs"], [])
        config = (
            self.entries("gen-pc-only")[0].path
            / "lib/cmake/mud-generated/gen-pc-onlyConfig.cmake"
        ).read_text(encoding="utf-8")
        self.assertIn("gen-pc-only::gen-pc-a", config)
        self.assertIn("GEN_PC_A=1", config)

    @unittest.skipUnless(sys.platform == "linux", "GNU ld's options")
    def test_linker_options_of_a_pc_file_stay_at_their_libraries(self):
        """--whole-archive takes in a part that nothing names, through the package mud writes and
        through mud's own pkg-config alike."""
        url, rev = self.lib_repo("gen-pc-whole")
        self.registry({})
        proj = self.project(
            "pc-whole",
            f"gen-pc-whole = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_pc_whole.hpp",
            "gen_pc_parts()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out, "1\n", msg=repr(run))

        pkg_config = self.tmp / "pkg-config"
        pkg_config.symlink_to(mudtest.MUD_BINARY)
        env = dict(self.env(), PKG_CONFIG_PATH=str(self.entries("gen-pc-whole")[0].path / "lib/pkgconfig"))
        flags = subprocess.run(
            [str(pkg_config), "--cflags", "--libs", "gen-pc-whole"],
            env=env, capture_output=True, text=True, check=True,
        ).stdout.split()
        apart = [f for f in flags if not f.startswith("-Wl,")] + [
            f for f in flags if f.startswith("-Wl,")
        ]
        # With the options after the libraries it links as well, and the part is not there.
        for order, parts in ((flags, "1\n"), (apart, "0\n")):
            with self.subTest(flags=order):
                app = self.tmp / "app"
                subprocess.run(
                    [os.environ.get("CXX", "c++"), str(proj / "src/main.cpp"), "-o", str(app), *order],
                    check=True,
                )
                ran = subprocess.run([str(app)], capture_output=True, text=True)
                self.assertEqual(ran.stdout, parts)

    @unittest.skipIf(sys.platform == "win32", "a Windows file name cannot hold a newline")
    def test_pc_file_name_is_not_code(self):
        url, rev = self.lib_repo("gen-pc-name")
        self.registry({})
        proj = self.project(
            "pc-name",
            f"gen-pc-name = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_pc_name.hpp",
            "gen_pc_name_value()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "3", msg=repr(run))
        self.assertIn("left out lib/pkgconfig/x)?message(FATAL_ERROR injected)?#.pc", run.err)
        meta = self.only_meta("gen-pc-name")
        self.assertEqual(meta["generated"]["files"], ["lib/pkgconfig/gen-pc-name.pc"])
        self.assertEqual(meta["default_targets"], ["gen-pc-name::gen-pc-name"])
        config = (
            self.entries("gen-pc-name")[0].path
            / "lib/cmake/mud-generated/gen-pc-nameConfig.cmake"
        ).read_text(encoding="utf-8")
        self.assertNotIn("injected", config)

    def test_package_from_headers_alone(self):
        url, rev = self.lib_repo("gen-headers")
        self.registry({})
        proj = self.project(
            "headers",
            f"gen-headers = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_headers.hpp",
            "gen_headers_value()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "7", msg=repr(run))
        meta = self.only_meta("gen-headers")
        self.assertEqual(meta["generated"]["from"], "headers")
        self.assertEqual(meta["default_targets"], ["gen-headers::gen-headers"])

    def test_no_rule_applies(self):
        url, rev = self.lib_repo("gen-two-libs")
        self.registry({})
        proj = self.project(
            "two-libs",
            f"gen-two-libs = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_two.hpp",
            "1",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`gen-two-libs` installs no CMake package", err, msg=repr(failed))
        self.assertIn("2 static libraries", failed.err, msg=repr(failed))
        self.assertEqual(self.entries("gen-two-libs"), [])

    def test_headers_and_one_static_library(self):
        url, rev = self.lib_repo("basic-no-package", tag="v1", branch="main")
        self.registry({})
        proj = self.project(
            "one-lib",
            f'basic-no-package = {{ git = {_toml_str(url)}, tag = "v1" }}',
            "basic_no_package.hpp",
            "1",
        )
        self.assertOk(self.mud("build", cwd=proj))
        meta = self.only_meta("basic-no-package")
        self.assertEqual(meta["generated"]["from"], "library")
        self.assertEqual(meta["default_targets"], ["basic-no-package::basic-no-package"])
        [package] = meta["packages"]
        self.assertEqual(
            package["targets"],
            [{"name": "basic-no-package::basic-no-package", "type": "STATIC_LIBRARY"}],
        )

    def test_config_with_variables_only(self):
        url, rev = self.lib_repo("gen-vars")
        self.registry({})
        proj = self.project(
            "vars",
            f"genvars = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_vars.hpp",
            "gen_vars_value()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "11", msg=repr(run))
        meta = self.only_meta("genvars")
        # The library's own config stays under its own name; the generated one takes another.
        finds = {p["find"]: p for p in meta["packages"]}
        self.assertEqual(sorted(finds), ["GenVars", "genvars-mud"])
        self.assertEqual(finds["GenVars"]["targets"], [])
        self.assertEqual(meta["generated"]["find"], "genvars-mud")
        self.assertEqual(meta["generated"]["from"], "headers")
        self.assertEqual(meta["default_targets"], ["genvars::genvars"])

    def test_unusable_targets_are_broken(self):
        url, rev = self.lib_repo("gen-missing-inc")
        self.registry({})
        dep = f"gen-missing-inc = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}"

        failed = self.mud(
            "build", cwd=self.project("broken-default", dep + " }", "gen_missing_inc.hpp", "1")
        )
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("gen-missing-inc::gen-missing-inc", err, msg=repr(failed))
        self.assertIn("include/missing, which does not exist", err, msg=repr(failed))
        self.assertIn("targets = [", failed.err, msg=repr(failed))

        meta = self.only_meta("gen-missing-inc")
        self.assertEqual(meta["default_targets"], ["gen-missing-inc::gen-missing-inc"])
        self.assertNotIn("generated", meta)
        broken = {b["find"]: b for b in meta["broken_configs"]}
        self.assertEqual(sorted(broken), ["GenMissingInc", "GenMissingIncLink"])
        self.assertIn("which does not exist", broken["GenMissingInc"]["error"])
        self.assertIn("GenNowhere::gen", broken["GenMissingIncLink"]["error"])
        # Threads::Threads is a platform target: linking it without looking it up is accepted.
        self.assertEqual(
            sorted(p["find"] for p in meta["packages"]),
            ["GenMissingIncExtra", "GenMissingIncThreads"],
        )

        proj = self.project(
            "broken-other",
            dep + ', targets = ["GenMissingIncExtra::extra"] }',
            "gen_missing_inc.hpp",
            "gen_missing_inc_extra_value()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "23", msg=repr(run))

    def test_refusal_undone_by_a_later_pass_is_not_kept(self):
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        url, rev = self.lib_repo("gen-opt-then-req")
        self.registry(
            {"ix-opt-dep": {"version": "1.0.0", "git": dep_url, "rev": dep_rev, "find": ["IxOptDep"]}}
        )
        proj = self.project(
            "opt-then-req",
            f"gen-opt-then-req = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}",
            "gen_opt_then_req.hpp",
            "gen_opt_then_req_value()",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "5", msg=repr(run))
        meta = self.only_meta("gen-opt-then-req")
        self.assertEqual(list(meta["deps"]), ["ix-opt-dep"])
        self.assertEqual(meta["optional_not_found"], [])
        records = list((self.home / "resolved").glob("*.json"))
        self.assertTrue(records)
        for record in records:
            text = record.read_text(encoding="utf-8")
            if "IxOptDep" not in text:
                continue
            for lookup in _lookups(json.loads(text)):
                if lookup.get("name") == "IxOptDep":
                    self.assertNotEqual(lookup.get("decision"), "refused", msg=text)


def _lookups(value):
    """Every object with a `decision` key anywhere in a recorded resolution."""
    if isinstance(value, dict):
        if "decision" in value:
            yield value
        for item in value.values():
            yield from _lookups(item)
    elif isinstance(value, list):
        for item in value:
            yield from _lookups(item)


if __name__ == "__main__":
    unittest.main()
