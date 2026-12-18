"""Wrapped mode with a manifest: docs/contracts/wrapped.md, stages 2 and 3 of adoption."""

import mudtest
from mudtest import MudTestCase

WRAPPED = '\n[cmake]\nroot = "CMakeLists.txt"\n'


def manifest(name, rest=""):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\n{rest}'


class WrappedManifest(MudTestCase):
    def test_options_are_passed_to_the_projects_configure(self):
        proj = self.project("wrapped/plain-exe")
        cmakelists = proj / "CMakeLists.txt"
        cmakelists.write_text(
            cmakelists.read_text(encoding="utf-8")
            + 'target_compile_definitions(plain PRIVATE "GREETING=\\"${PLAIN_GREETING}\\"")\n',
            encoding="utf-8",
        )
        (proj / "main.cpp").write_text(
            '#include <cstdio>\nint main() { std::puts(GREETING); }\n', encoding="utf-8"
        )
        (proj / "mud.toml").write_text(
            manifest("plain", WRAPPED + 'options = { PLAIN_GREETING = "from mud.toml" }\n'),
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "from mud.toml\n", msg=repr(res))
        self.assertIn("Configuring plain v0.1.0 (dev)", res.err, msg=repr(res))

    @mudtest.without_dependencies_on_windows
    def test_the_projects_find_package_is_answered_from_the_store(self):
        url, _ = self.lib_repo("alpha")
        proj = self.project("wrapped/find-package")

        # Without mud.toml the lookup is not a dependency of this build.
        bare = self.mud("build", cwd=proj)
        self.assertExit(bare, 1)
        self.assertIn("alpha", bare.err, msg=repr(bare))

        (proj / "mud.toml").write_text(
            manifest("uses-alpha", WRAPPED + f'\n[dependencies]\nalpha = {{ git = "{url}", tag = "v1" }}\n'),
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "alpha_value() = 11\n", msg=repr(res))
        self.assertTrue((proj / "mud.lock").is_file())
        self.assertEqual(len(self.entries("alpha")), 1)
        requests = (proj / ".mud" / "build" / "dev" / ".mud-hook" / "requests.json").read_text(encoding="utf-8")
        self.assertIn('"store"', requests)

    def test_targets_in_both_places_link_each_other(self):
        proj = self.project("wrapped/mixed")

        run_tool = self.mud("run", "--bin", "tool", cwd=proj)
        self.assertOk(run_tool)
        # tool (mud.toml) -> mixed (mud.toml) -> core (CMake); late (CMake, defined last) reached.
        self.assertEqual(run_tool.out, "tool: greet() = 42, late reached\n", msg=repr(run_tool))

        # app (CMake) -> mixed::mixed (mud.toml).
        run_app = self.mud("run", "--bin", "app", cwd=proj)
        self.assertOk(run_app)
        self.assertEqual(run_app.out, "app: greet() = 42\n", msg=repr(run_app))

        # app is the program of the project's test app_runs, so only tool is offered; --bin
        # still reaches app.
        default = self.mud("run", cwd=proj)
        self.assertOk(default)
        self.assertEqual(default.out, "tool: greet() = 42, late reached\n", msg=repr(default))
        self.assertIn("Running .mud/build/dev/bin/tool", default.err, msg=repr(default))

        # The project's CTest test and the one from mud.toml.
        test = self.mud("test", cwd=proj)
        self.assertOk(test)
        self.assertIn("Testing 2 tests", test.err, msg=repr(test))
        self.assertIn("app_runs", test.out, msg=repr(test))
        self.assertIn("lib_test", test.out, msg=repr(test))
        only = self.mud("test", "lib_test", cwd=proj)
        self.assertOk(only)
        self.assertIn("Testing 1 test", only.err, msg=repr(only))

    def test_project_calls_in_subdirectories_include_the_targets_once(self):
        proj = self.project("wrapped/multi-project")
        res = self.mud("run", "--bin", "multi_tool", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "multi_tool\n", msg=repr(res))
        seen = (proj / ".mud" / "build" / "dev" / "seen.txt").read_text(encoding="utf-8")
        self.assertEqual(seen, "multi bin_multi_tool\n")

    def test_without_conventions_existing_folders_are_not_targets(self):
        proj = self.make_project(
            "layout",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(layout CXX)\n"
                "add_executable(layout src/main.cpp)\n",
                "src/main.cpp": '#include <cstdio>\nint main() { std::puts("cmake"); }\n',
                "tests/other.cpp": "int main() { return 1; }\n",
                "mud.toml": manifest("layout", WRAPPED),
            },
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "cmake\n", msg=repr(res))
        test = self.mud("test", cwd=proj)
        self.assertOk(test)
        self.assertIn("Testing no tests", test.err, msg=repr(test))

        # With conventions, src/main.cpp is also mud's executable, and tests/other.cpp a test.
        (proj / "mud.toml").write_text(
            manifest("layout", WRAPPED + "conventions = true\n"), encoding="utf-8"
        )
        several = self.mud("run", cwd=proj)
        self.assertExit(several, 2)
        self.assertIn("bin_layout, layout", several.err, msg=repr(several))
        failing = self.mud("test", cwd=proj)
        self.assertExit(failing, 1)

    def test_a_manifest_with_no_root_beside_a_cmakelists_is_an_error(self):
        proj = self.project("wrapped/plain-exe")
        (proj / "mud.toml").write_text(manifest("plain"), encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`CMakeLists.txt` is beside mud.toml, which has no `cmake.root`", message)
        self.assertIn('root = "CMakeLists.txt"', help_line)

    def test_root_errors(self):
        proj = self.make_project(
            "bad-root",
            {"mud.toml": manifest("bad-root", WRAPPED), "src/main.cpp": "int main() {}\n"},
        )
        missing = self.mud("build", cwd=proj)
        self.assertExit(missing, 2)
        message, _ = self.assertErrorFormat(missing)
        self.assertIn("the file named by `cmake.root` does not exist: `CMakeLists.txt`", message)

        (proj / "mud.toml").write_text(
            manifest("bad-root", '\n[cmake]\nroot = "build.cmake"\n'), encoding="utf-8"
        )
        named = self.mud("build", cwd=proj)
        self.assertExit(named, 2)
        self.assertIn("must name a file called CMakeLists.txt", named.err, msg=repr(named))

    def test_switching_from_native_to_wrapped_starts_the_build_directory_afresh(self):
        proj = self.make_project(
            "switch",
            {
                "mud.toml": manifest("switch"),
                "src/main.cpp": '#include <cstdio>\nint main() { std::puts("native"); }\n',
            },
        )
        native = self.mud("run", cwd=proj)
        self.assertOk(native)
        self.assertEqual(native.out, "native\n", msg=repr(native))
        self.assertFalse((proj / ".mud" / "gen" / "mud-targets.cmake").exists())

        (proj / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\nproject(switch CXX)\n"
            "add_executable(switch src/main.cpp)\n",
            encoding="utf-8",
        )
        (proj / "mud.toml").write_text(manifest("switch", WRAPPED), encoding="utf-8")
        wrapped = self.mud("run", cwd=proj)
        self.assertOk(wrapped)
        self.assertEqual(wrapped.out, "native\n", msg=repr(wrapped))
        self.assertIn("Running .mud/build/dev/switch", wrapped.err, msg=repr(wrapped))
