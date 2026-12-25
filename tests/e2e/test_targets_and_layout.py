"""End-to-end tests for layout conventions, target model, whole-archive linking, and language modes."""

from mudtest import MudTestCase, folder_links


class TargetsAndLayoutTest(MudTestCase):
    def test_app_lib_test_whole_archive_self_registration(self):
        proj = self.project("app-lib-test")

        run_res = self.mud("run", "--", "first", "second", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(
            run_res.out,
            "Hello from game! 2 + 3 = 5, systems = 1\narg: first\narg: second\n",
            msg=repr(run_res),
        )

        # The test target must also receive the whole static library (registered_systems() == 1).
        self.assertOk(self.mud("test", cwd=proj))

    def test_lib_only_builds_and_tests(self):
        proj = self.project("lib-only")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

    def test_header_only_library_with_test(self):
        proj = self.project("header-only")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertOk(self.mud("test", cwd=proj))

    def test_explicit_bin_and_test_tables(self):
        proj = self.project("explicit-targets")

        res_tool = self.mud("run", "--bin", "tool", cwd=proj)
        self.assertOk(res_tool)
        self.assertEqual(res_tool.out, "tool:19\n", msg=repr(res_tool))

        res_other = self.mud("run", "--bin", "other", cwd=proj)
        self.assertOk(res_other)
        self.assertEqual(res_other.out, "other\n", msg=repr(res_other))

        # tests/ignored.cpp exits 1; passing proves explicit [[test]] disables test discovery.
        self.assertOk(self.mud("test", cwd=proj))

    def test_lib_overrides_shared_sources_include_and_defines(self):
        proj = self.project("lib-config")

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "lib=10 def=77 excluded=0\n", msg=repr(run_res))

        self.assertOk(self.mud("test", cwd=proj))

    def test_c_project_builds_runs_and_tests(self):
        proj = self.project("c-project")

        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "sum=5 stdc=201710\n", msg=repr(run_res))

        self.assertOk(self.mud("test", cwd=proj))

    def test_lib_bin_and_test_may_share_package_name(self):
        proj = self.make_project(
            "same-name",
            {
                "mud.toml": '[package]\nname = "same"\nversion = "0.1.0"\ncpp = 20\n',
                "include/same/same.hpp": "#pragma once\nnamespace same { int val(); }\n",
                "src/same.cpp": '#include "same/same.hpp"\nnamespace same { int val() { return 5; } }\n',
                "src/main.cpp": (
                    '#include <cstdio>\n#include "same/same.hpp"\n'
                    'int main() { std::printf("same=%d\\n", same::val()); return 0; }\n'
                ),
                "tests/same.cpp": (
                    '#include "same/same.hpp"\n'
                    "int main() { return same::val() == 5 ? 0 : 1; }\n"
                ),
            },
        )
        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "same=5\n", msg=repr(run_res))
        self.assertOk(self.mud("test", cwd=proj))

    def test_alternate_extensions_and_hidden_files_skipped(self):
        proj = self.make_project(
            "ext-hidden",
            {
                "mud.toml": '[package]\nname = "ext_hidden"\nversion = "0.1.0"\ncpp = 20\n',
                "include/ext/val.hpp": "#pragma once\nint ext_val();\n",
                "src/val.cc": '#include "ext/val.hpp"\nint ext_val() { return 11; }\n',
                "src/main.cxx": (
                    '#include <cstdio>\n#include "ext/val.hpp"\n'
                    'int main() { std::printf("ext=%d\\n", ext_val()); return 0; }\n'
                ),
                "tests/check.cc": (
                    '#include "ext/val.hpp"\n'
                    "int main() { return ext_val() == 11 ? 0 : 1; }\n"
                ),
                # Hidden file and hidden directory must be skipped (would fail to compile if included).
                "src/.hidden.cpp": "this is not valid C++ @@@\n",
                "src/.hidden_dir/bad.cpp": "also not valid C++ @@@\n",
                "tests/.hidden_test.cpp": "still not valid C++ @@@\n",
            },
        )
        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "ext=11\n", msg=repr(run_res))
        self.assertOk(self.mud("test", cwd=proj))

    def test_a_linked_folder_is_built_like_a_folder(self):
        for number, (kind, make) in enumerate(folder_links().items()):
            with self.subTest(kind=kind):
                shared = self.make_project(f"shared{number}", {
                    "s.cpp": "int s() { return 7; }\n", "inc/s.h": "int s();\n"})
                lib = self.make_project(f"linked{number}", {
                    "mud.toml": '[package]\nname = "linked"\nversion = "0.1.0"\n',
                    "src/bin/seven.cpp": '#include "s.h"\nint main() { return s() - 7; }\n'})
                make(shared, lib / "src" / "shared")
                make(shared / "inc", lib / "include")
                self.assertOk(self.mud("run", cwd=lib))

                # And as a dependency, with a link that stays inside it.
                lib = self.make_project(f"linked{number}/inside", {
                    "mud.toml": '[package]\nname = "linked"\nversion = "0.1.0"\n',
                    "common/s.cpp": "int s() { return 7; }\n", "include/s.h": "int s();\n",
                    "src/.keep": ""})
                make(lib / "common", lib / "src" / "common")
                app = self.make_project(f"app{number}", {
                    "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                                f'linked = {{ path = "../linked{number}/inside" }}\n',
                    "src/main.cpp": "#include <s.h>\nint main() { return s() - 7; }\n"})
                self.assertOk(self.mud("run", cwd=app))

    def test_prerelease_version_is_accepted(self):
        proj = self.project("exe-only")
        (proj / "mud.toml").write_text(
            '[package]\nname = "exe_only"\nversion = "0.1.0-alpha.1"\ncpp = 20\n',
            encoding="utf-8",
        )
        run_res = self.mud("run", cwd=proj)
        self.assertOk(run_res)
        self.assertEqual(run_res.out, "hello from exe-only\n", msg=repr(run_res))
