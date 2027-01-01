"""A dependency that some profiles have (docs/contracts/manifest.md, "Dependencies of some
profiles")."""

import shutil

from mudtest import MudTestCase

PACKAGE = '[package]\nname = "app"\nversion = "0.1.0"\n'
WRAPPED = '\n[cmake]\nroot = "CMakeLists.txt"\n'
GUARDED = (
    "#include <cstdio>\n"
    "#if __has_include(<basic_leaf.hpp>)\n"
    "#include <basic_leaf.hpp>\n"
    'int main() { std::printf("leaf %d\\n", basic_leaf_value()); }\n'
    "#else\n"
    'int main() { std::puts("no leaf"); }\n'
    "#endif\n"
)
UNGUARDED = "#include <basic_leaf.hpp>\nint main() { return basic_leaf_value() == 0; }\n"
SKIPPING = "Skipping `{}`, which mud.toml has in the dev profile only"


class Profiles(MudTestCase):
    def entry(self, lib, **extra):
        url, rev = self.lib_repo(lib)
        return {"version": "1.0.0", "git": url, "rev": rev, **extra}

    def leaf(self, main=GUARDED, manifest="", table="dependencies", **files):
        """A project with `basic-leaf` in the dev profile only."""
        self.registry({"basic-leaf": self.entry("basic-leaf")})
        return self.make_project(
            "app",
            {
                "mud.toml": f'{PACKAGE}{manifest}\n[{table}]\n'
                'basic-leaf = { version = "1", profiles = ["dev"] }\n',
                "src/main.cpp": main,
                **files,
            },
        )

    def assertSkipped(self, completed, name="basic-leaf"):
        self.assertIn(SKIPPING.format(name), completed.err, msg=repr(completed))

    def test_a_release_build_leaves_it_out_and_the_code_is_guarded(self):
        proj = self.leaf(**{"build.cmake": (
            "if(TARGET basic-leaf::basic-leaf)\n"
            '  file(WRITE "${CMAKE_BINARY_DIR}/has-target" "")\n'
            "endif()\n")})
        release = self.mud("run", "--release", cwd=proj)
        self.assertOk(release)
        self.assertEqual(release.out, "no leaf\n")
        self.assertSkipped(release)
        self.assertFalse((proj / ".mud/build/release/has-target").exists())
        # Not fetched and not built, and pinned all the same: without the network.
        self.assertEqual(self.entries("basic-leaf"), [])
        self.assertEqual(list((self.home / "src").glob("basic-leaf*")), [])
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('name = "basic-leaf"', lock)

        dev = self.mud("run", cwd=proj)
        self.assertOk(dev)
        self.assertRegex(dev.out, r"^leaf \d+\n$")
        self.assertNotIn("Skipping", dev.err)
        self.assertTrue((proj / ".mud/build/dev/has-target").exists())
        self.assertEqual(len(self.entries("basic-leaf")), 1)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)

        # Neither profile is configured again for the other's sake.
        for flags in ((), ("--release",), ()):
            again = self.mud("build", *flags, cwd=proj)
            self.assertOk(again)
            self.assertNotIn("Configuring", again.err, msg=repr(again))
            self.assertNotIn("Building", again.err, msg=repr(again))
        self.assertEqual(self.mud("run", "--release", cwd=proj).out, "no leaf\n")

    def test_only_in_release(self):
        proj = self.leaf()
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        (proj / "mud.toml").write_text(text.replace('["dev"]', '["release"]'), encoding="utf-8")
        dev = self.mud("run", cwd=proj)
        self.assertOk(dev)
        self.assertEqual(dev.out, "no leaf\n")
        self.assertRegex(self.mud("run", "--release", cwd=proj).out, r"^leaf \d+\n$")

    def test_a_forgotten_guard_is_explained(self):
        proj = self.leaf(UNGUARDED)
        # Known by its name in the header, before anything was built.
        header = "`basic_leaf.hpp` belongs to `basic-leaf`, which mud.toml has in the dev profile only"
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("build", "--release", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn(header, res.err, msg=repr(res))
        self.assertIn("#if __has_include(<basic_leaf.hpp>)", res.err)
        self.assertNotIn("mud add", res.err)

    def test_a_target_that_is_not_there_is_explained(self):
        proj = self.leaf(**{"build.cmake":
                            "target_link_libraries(bin_app PRIVATE basic-leaf::basic-leaf)\n"})
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("build", "--release", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("mud.toml has `basic-leaf` in the dev profile only", res.err, msg=repr(res))
        self.assertIn("if(TARGET", res.err)
        # CMake has other words for it where a command changes the target.
        (proj / "build.cmake").write_text(
            "target_compile_definitions(basic-leaf::basic-leaf INTERFACE X)\n", encoding="utf-8")
        res = self.mud("build", "--release", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("use its targets inside `if(TARGET <name>)`", res.err, msg=repr(res))

    def test_a_library_whose_file_has_capitals_is_explained(self):
        """Its name says nothing of the package, which the dev build's store does."""
        self.registry({"ix-multi-pkg": self.entry("ix-multi-pkg", targets=["IxMultiCore::IxMultiCore"])})
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\nix-multi-pkg = {{ version = "1", profiles = ["dev"] }}\n',
            "src/main.cpp": "int main() {}\n",
            "build.cmake": 'if(CMAKE_BUILD_TYPE STREQUAL "Release")\n'
                           "  target_link_libraries(bin_app PRIVATE IxMultiExtra)\nendif()\n"})
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("build", "--release", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("`IxMultiExtra` belongs to `ix-multi-pkg`, which mud.toml has in the dev profile only",
                      res.err, msg=repr(res))

    def test_a_release_build_needs_no_source_and_no_network_for_it(self):
        url, _ = self.lib_repo("basic-leaf")
        self.registry({})
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\n'
            f'basic-leaf = {{ git = "{url}", tag = "v1", profiles = ["dev"] }}\n'
            'not-in-index = { version = "3", profiles = ["dev"] }\n',
            "src/main.cpp": GUARDED,
        })
        shutil.move(self.tmp / "libs", self.tmp / "gone")
        self.assertOk(self.mud("build", "--release", cwd=proj))
        # What it could not pin is left to the build that uses it, which says what is wrong.
        self.assertFalse((proj / "mud.lock").exists())
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("`not-in-index`", res.err, msg=repr(res))

    def test_a_package_that_another_dependency_needs_is_built(self):
        self.registry({"basic-leaf": self.entry("basic-leaf"), "basic-mid": self.entry("basic-mid")})
        main = "#include <basic_mid.hpp>\nint main() { return basic_mid_value() == 0; }\n"
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\nbasic-mid = "1"\n'
            'basic-leaf = { version = "1", profiles = ["dev"] }\n',
            "src/main.cpp": main,
        })
        self.assertOk(self.mud("run", "--release", cwd=proj))
        self.assertEqual(len(self.entries("basic-leaf")), 1)

    def test_dependencies_of_one_are_left_out_with_it(self):
        self.registry({"basic-leaf": self.entry("basic-leaf"), "basic-mid": self.entry("basic-mid")})
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\n'
            'basic-mid = { version = "1", profiles = ["dev"] }\n',
            "src/main.cpp": "int main() { return 0; }\n",
        })
        self.assertOk(self.mud("build", cwd=proj))
        lock = (proj / "mud.lock").read_text(encoding="utf-8")
        self.assertIn('name = "basic-leaf"', lock)
        built = len(self.entries("basic-leaf"))
        self.assertOk(self.mud("build", "--release", cwd=proj))
        self.assertEqual(len(self.entries("basic-leaf")), built)
        self.assertEqual((proj / "mud.lock").read_text(encoding="utf-8"), lock)

    def test_dev_dependencies_and_tests(self):
        proj = self.leaf("int main() { return 0; }\n", table="dev-dependencies", **{
            "tests/leaf.cpp": GUARDED})
        release = self.mud("test", "--release", cwd=proj)
        self.assertOk(release)
        self.assertSkipped(release)
        self.assertEqual(self.entries("basic-leaf"), [])
        self.assertOk(self.mud("test", cwd=proj))
        self.assertEqual(len(self.entries("basic-leaf")), 1)

    def test_status_tree_and_info_say_so(self):
        proj = self.leaf()
        self.assertRegex(self.mud("status", cwd=proj).out,
                         r"basic-leaf +mud store, dev profile only, not built\n")
        self.assertOk(self.mud("build", "--release", cwd=proj))
        self.assertRegex(self.mud("status", cwd=proj).out,
                         r"basic-leaf +mud store 1.0.0, dev profile only, not built\n")
        tree = self.mud("tree", cwd=proj)
        self.assertEqual(tree.out, "app v0.1.0\n  basic-leaf 1.0.0 (dev only)\n")
        self.assertEqual(tree.err, "", msg=repr(tree)) # nothing is missing from that build
        info = self.mud("info", "basic-leaf", cwd=proj)
        self.assertIn("[dependencies] of mud.toml, in the dev profile only\n", info.out)
        self.assertOk(self.mud("build", cwd=proj))
        self.assertRegex(self.mud("status", cwd=proj).out,
                         r"basic-leaf +mud store 1.0.0, dev profile only, isolated\n")
        self.assertEqual(self.mud("tree", "--why", "basic-leaf", cwd=proj).out,
                         "app v0.1.0 -> basic-leaf 1.0.0 (dev only)\n")

    def test_add(self):
        self.registry({"basic-leaf": self.entry("basic-leaf"), "alpha": self.entry("alpha")})
        proj = self.make_project("app", {"mud.toml": PACKAGE, "src/main.cpp": GUARDED})
        added = self.mud("add", "basic-leaf", "--profile", "dev", cwd=proj)
        self.assertOk(added)
        self.assertIn("Adding basic-leaf 1.0.0 to dependencies, in the dev profile only", added.err)
        self.assertOk(self.mud("add", "alpha", cwd=proj))
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('basic-leaf = { version = "1.0.0", profiles = ["dev"] }\n', text)
        self.assertIn('alpha = "1.0.0"\n', text)
        self.assertIn('name = "basic-leaf"', (proj / "mud.lock").read_text(encoding="utf-8"))
        # One that is there already is not changed behind the user's back.
        res = self.mud("add", "alpha", "--profile", "dev", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn('write `profiles = ["dev"]` in its entry in mud.toml', res.err, msg=repr(res))
        kept = self.mud("add", "basic-leaf", cwd=proj)
        self.assertOk(kept)
        self.assertIn("Keeping basic-leaf 1.0.0 in dependencies", kept.err)
        self.assertIn("warning: `basic-leaf` is in the dev profile only: to have it in every build, "
                      "remove `profiles` from its entry in mud.toml\n", kept.err)
        res = self.mud("add", "alpha", "--profile", "debug", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("the profiles are: dev, release", res.err, msg=repr(res))

    def test_an_unknown_profile_and_an_empty_list_are_errors(self):
        for value, said in (('["debug"]', "names a profile that does not exist: `debug`"),
                            ("[]", "is empty")):
            proj = self.make_project("app", {
                "mud.toml": f'{PACKAGE}\n[dependencies]\nfmt = {{ version = "12", profiles = {value} }}\n',
                "src/main.cpp": "int main() {}\n",
            })
            res = self.mud("build", cwd=proj)
            self.assertExit(res, 2)
            self.assertErrorFormat(res, require_help=True)
            self.assertIn(said, res.err, msg=repr(res))
            self.assertIn("dev, release", res.err)


class CMakeProjects(MudTestCase):
    def wrapped(self, fixture, extra=""):
        url, rev = self.lib_repo("alpha")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})
        proj = self.project(fixture)
        (proj / "mud.toml").write_text(
            f'[package]\nname = "{proj.name}"\nversion = "0.1.0"\n{WRAPPED}{extra}'
            '\n[dependencies]\nalpha = { version = "1", profiles = ["dev"] }\n',
            encoding="utf-8")
        return proj

    def test_an_optional_lookup_is_not_found_in_the_other_profile(self):
        proj = self.wrapped("wrapped/optional-find")
        self.assertEqual(self.mud("run", "--release", cwd=proj).out, "without alpha\n")
        self.assertEqual(self.entries("alpha"), [])
        dev = self.mud("run", cwd=proj)
        self.assertOk(dev)
        self.assertNotEqual(dev.out, "without alpha\n")

    def test_a_required_lookup_names_the_cause(self):
        proj = self.wrapped("wrapped/find-package")
        self.assertOk(self.mud("build", cwd=proj))
        res = self.mud("build", "--release", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn("error: `find-package` requires the CMake package `alpha`, and mud.toml has "
                      "`alpha` in the dev profile only", res.err, msg=repr(res))
        self.assertNotIn("mud add", res.err)

    def test_a_library_the_project_fetches_itself_is_built_all_the_same(self):
        url, rev = self.lib_repo("alpha")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "rev": rev}})
        proj = self.make_project("fetches", {
            "mud.toml": f'[package]\nname = "fetches"\nversion = "0.1.0"\n{WRAPPED}'
                        '\n[dependencies]\nalpha = { version = "1", profiles = ["dev"] }\n',
            "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(fetches LANGUAGES C CXX)\n"
                              "include(FetchContent)\n"
                              f"FetchContent_Declare(alpha GIT_REPOSITORY {url} GIT_TAG {rev})\n"
                              "FetchContent_MakeAvailable(alpha)\nadd_executable(fetches main.cpp)\n"
                              "target_link_libraries(fetches PRIVATE alpha::alpha)\n",
            "main.cpp": "#include <alpha/alpha.h>\nint main() { return alpha_value() == 11 ? 0 : 1; }\n",
        })
        self.assertOk(self.mud("run", "--release", cwd=proj))
        self.assertEqual(len(self.entries("alpha")), 1)

    def test_an_open_build_does_not_take_the_copy_of_this_machine(self):
        proj = self.wrapped("wrapped/optional-find", 'from-machine = ["*"]\n')
        machine = self.tmp / "machine"
        config = machine / "lib" / "cmake" / "alpha"
        config.mkdir(parents=True)
        (config / "alphaConfig.cmake").write_text("", encoding="utf-8")
        env = {**self.env(), "CMAKE_PREFIX_PATH": str(machine)}
        # Which it does where mud.toml does not name the library.
        text = (proj / "mud.toml").read_text(encoding="utf-8")
        for manifest, out in ((text[:text.index("[dependencies]")], "with alpha\n"),
                              (text, "without alpha\n"),
                              (text[:text.index("[dependencies]")], "with alpha\n")):
            (proj / "mud.toml").write_text(manifest, encoding="utf-8")
            res = self.mud("run", "--release", cwd=proj, env=env)
            self.assertOk(res)
            self.assertEqual(res.out, out, msg=repr(res))


class Workspaces(MudTestCase):
    def test_each_member_has_it_in_its_own_profiles(self):
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "rev": rev}})

        def member(name, dependencies, main):
            return {f"{name}/mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n'
                                        f'\n[dependencies]\n{dependencies}',
                    f"{name}/src/main.cpp": main}

        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["one", "two", "overlay"]\n',
            **member("one", 'basic-leaf = { version = "1", profiles = ["dev"] }\n'
                            'overlay = { path = "../overlay", profiles = ["dev"] }\n',
                     GUARDED.replace("int main() {", "#if __has_include(<overlay/overlay.hpp>)\n"
                                     "int main() {", 1).replace(
                         "#else", '#else\nint main() { std::puts("mixed"); }\n#endif\n#else', 1)),
            **member("two", 'basic-leaf = "1"\n', UNGUARDED),
            "overlay/mud.toml": '[package]\nname = "overlay"\nversion = "0.1.0"\n',
            "overlay/include/overlay/overlay.hpp": "#pragma once\n",
        })
        dev = self.mud("run", "-p", "one", cwd=root)
        self.assertOk(dev)
        self.assertRegex(dev.out, r"^leaf \d+\n$")
        release = self.mud("run", "-p", "one", "--release", cwd=root)
        self.assertOk(release)
        self.assertEqual(release.out, "no leaf\n", msg=repr(release))
        self.assertOk(self.mud("build", "--release", cwd=root)) # `two` has it in both
        again = self.mud("build", cwd=root)
        self.assertOk(again)
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        tree = self.mud("tree", cwd=root)
        self.assertIn("one v0.1.0\n  basic-leaf 1.0.0 (dev only)\n  overlay v0.1.0 (member) (dev only)\n",
                      tree.out)
        self.assertIn("two v0.1.0\n  basic-leaf 1.0.0\n", tree.out)


class Libraries(MudTestCase):
    def test_a_mud_library_has_it_in_the_profile_that_is_built(self):
        url, rev = self.lib_repo("basic-leaf")
        self.registry({"basic-leaf": {"version": "1.0.0", "git": url, "rev": rev}})
        self.make_project("greet", {
            "mud.toml": '[package]\nname = "greet"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'basic-leaf = { version = "1", profiles = ["dev"] }\n',
            "include/greet.hpp": "int greet();\n",
            "src/greet.cpp": "#if __has_include(<basic_leaf.hpp>)\nint greet() { return 1; }\n"
                             "#else\nint greet() { return 2; }\n#endif\n",
        })
        proj = self.make_project("app", {
            "mud.toml": f'{PACKAGE}\n[dependencies]\ngreet = {{ path = "../greet" }}\n',
            "src/main.cpp": '#include <cstdio>\n#include <greet.hpp>\n'
                            'int main() { std::printf("%d\\n", greet()); }\n',
        })
        self.assertEqual(self.mud("run", "--release", cwd=proj).out, "2\n")
        self.assertEqual(self.entries("basic-leaf"), [])
        self.assertEqual(self.mud("run", cwd=proj).out, "1\n")
