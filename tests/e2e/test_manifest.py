"""End-to-end tests for manifest validation, error formatting, and layout errors."""

from mudtest import MudTestCase


class ManifestTest(MudTestCase):
    def test_unknown_key_exits_2_and_suggests_close_spelling(self):
        proj = self.project("bad-unknown-key")

        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("warning", res.err, msg=repr(res))
        self.assertIn("warnings", res.err, msg=repr(res))

    def test_distant_unknown_key_and_unknown_table_exit_2(self):
        proj_key = self.make_project(
            "bad-distant-key",
            {
                "mud.toml": (
                    '[package]\nname = "demo"\nversion = "0.1.0"\n'
                    "zzz_unknown_key = 1\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res_key = self.mud("build", cwd=proj_key)
        self.assertExit(res_key, 2)
        self.assertErrorFormat(res_key)
        self.assertIn("zzz_unknown_key", res_key.err, msg=repr(res_key))

        proj_tbl = self.make_project(
            "bad-unknown-table",
            {
                "mud.toml": (
                    '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                    "[bogus_table]\nx = 1\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res_tbl = self.mud("build", cwd=proj_tbl)
        self.assertExit(res_tbl, 2)
        self.assertErrorFormat(res_tbl)
        self.assertIn("bogus_table", res_tbl.err, msg=repr(res_tbl))

    def test_wrong_type_exits_2_naming_key_expected_type_and_line(self):
        proj = self.project("bad-wrong-type")

        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("version", res.err, msg=repr(res))
        self.assertIn("string", res.err.lower(), msg=repr(res))
        self.assertIn("3", res.err, msg=repr(res))

        # Also check boolean type mismatch on a specific line.
        proj_bool = self.make_project(
            "bad-bool-type",
            {
                "mud.toml": (
                    '[package]\n'
                    'name = "demo"\n'
                    'version = "0.1.0"\n'
                    "\n"
                    "[build]\n"
                    'warnings-as-errors = "yes"\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res_bool = self.mud("build", cwd=proj_bool)
        self.assertExit(res_bool, 2)
        self.assertErrorFormat(res_bool)
        self.assertIn("warnings-as-errors", res_bool.err, msg=repr(res_bool))
        self.assertIn("bool", res_bool.err.lower(), msg=repr(res_bool))
        self.assertIn("6", res_bool.err, msg=repr(res_bool))

    def test_reserved_cmake_root_exits_2(self):
        proj = self.project("bad-reserved")

        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)
        self.assertIn("not supported yet", res.err.lower(), msg=repr(res))

    def test_reserved_overrides_and_profile_tables_exit_2(self):
        cases = {
            "overrides": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                "[overrides]\nx = 1\n"
            ),
            "profile": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                "[profile.release]\nx = 1\n"
            ),
        }
        for label, toml_text in cases.items():
            with self.subTest(table=label):
                proj = self.make_project(
                    f"reserved-{label}",
                    {
                        "mud.toml": toml_text,
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertIn("not supported yet", res.err.lower(), msg=repr(res))

    def test_malformed_toml_exits_2(self):
        proj = self.make_project(
            "bad-syntax",
            {
                "mud.toml": '[package\nname = "broken\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res)

    def test_missing_required_package_fields_exit_2(self):
        cases = {
            "missing-package-table": "[build]\nwarnings-as-errors = false\n",
            "missing-name": '[package]\nversion = "0.1.0"\n',
            "missing-version": '[package]\nname = "demo"\n',
        }
        for label, toml_text in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(
                    label,
                    {
                        "mud.toml": toml_text,
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)

    def test_invalid_package_values_exit_2(self):
        cases = {
            "uppercase-name": '[package]\nname = "BadName"\nversion = "0.1.0"\n',
            "digit-start-name": '[package]\nname = "1demo"\nversion = "0.1.0"\n',
            "bad-version": '[package]\nname = "demo"\nversion = "1.2"\n',
            "bad-cpp-std": '[package]\nname = "demo"\nversion = "0.1.0"\ncpp = 98\n',
            "bad-c-std": '[package]\nname = "demo"\nversion = "0.1.0"\nc = 89\n',
            "bad-warnings": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[build]\nwarnings = "extreme"\n'
            ),
        }
        for label, toml_text in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(
                    label,
                    {
                        "mud.toml": toml_text,
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)

    def test_path_escaping_and_absolute_paths_exit_2(self):
        cases = {
            "parent-escape": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[[bin]]\nname = "app"\nmain = "../outside.cpp"\n'
            ),
            "absolute-path": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[[bin]]\nname = "app"\nmain = "/tmp/outside.cpp"\n'
            ),
        }
        for label, toml_text in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(label, {"mud.toml": toml_text})
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)

    def test_nothing_to_build_is_error(self):
        proj = self.make_project(
            "nothing-to-build",
            {"mud.toml": '[package]\nname = "empty"\nversion = "0.1.0"\ncpp = 20\n'},
        )
        res = self.mud("build", cwd=proj)
        self.assertFailed(res)
        self.assertErrorFormat(res)

    def test_duplicate_target_names_are_error(self):
        proj_bin = self.make_project(
            "dup-bin",
            {
                "mud.toml": (
                    '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                    '[[bin]]\nname = "dup"\nmain = "apps/a.cpp"\n\n'
                    '[[bin]]\nname = "dup"\nmain = "apps/b.cpp"\n'
                ),
                "apps/a.cpp": "int main() { return 0; }\n",
                "apps/b.cpp": "int main() { return 0; }\n",
            },
        )
        res_bin = self.mud("build", cwd=proj_bin)
        self.assertFailed(res_bin)
        self.assertErrorFormat(res_bin)

        proj_test = self.make_project(
            "dup-test",
            {
                "mud.toml": (
                    '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                    '[[test]]\nname = "dup"\nmain = "checks/a.cpp"\n\n'
                    '[[test]]\nname = "dup"\nmain = "checks/b.cpp"\n'
                ),
                "checks/a.cpp": "int main() { return 0; }\n",
                "checks/b.cpp": "int main() { return 0; }\n",
            },
        )
        res_test = self.mud("build", cwd=proj_test)
        self.assertFailed(res_test)
        self.assertErrorFormat(res_test)

    def test_invalid_option_names_exit_2(self):
        cases = {
            "empty-cmake-opt": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[cmake]\noptions = { "" = true }\n'
            ),
            "equals-cmake-opt": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[cmake]\noptions = { "FOO=BAR" = true }\n'
            ),
            "space-cmake-opt": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[cmake.options]\n"FOO BAR" = 1\n'
            ),
            "bad-dep-opt": (
                '[package]\nname = "demo"\nversion = "0.1.0"\n\n'
                '[dependencies]\nfmt = { git = "https://example.com/fmt.git", tag = "v1", options = { "BAD=OPT" = 1 } }\n'
            ),
        }
        for label, toml_text in cases.items():
            with self.subTest(case=label):
                proj = self.make_project(
                    label,
                    {
                        "mud.toml": toml_text,
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res, require_help=True)
                self.assertIn("6", res.err, msg=repr(res))
                self.assertEqual([p.name for p in (proj / ".mud").iterdir()], ["lock"])
