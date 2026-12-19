"""End-to-end tests of compiler seeds (docs/contracts/toolchain.md, "Compiler seeds"): one
compiler detection reused by every fresh build folder that would repeat it."""

import json
import os
import shutil
import stat

import mudtest
from mudtest import MudTestCase

MAIN = '#include <cstdio>\n#include "basic_leaf.hpp"\nint main() { std::printf("%d\\n", basic_leaf_value() + 1); return 0; }\n'


def manifest(leaf_url, cpp=20, rev=None):
    pin = f'rev = "{rev}"' if rev else 'tag = "v1"'
    return (
        f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = {cpp}\n'
        f'\n[dependencies]\nbasic-leaf = {{ git = "{leaf_url}", {pin} }}\n'
    )


@mudtest.without_dependencies_on_windows
class CompilerSeedTest(MudTestCase):
    def app(self, leaf_url, **settings):
        return self.make_project(
            "app", {"mud.toml": manifest(leaf_url, **settings), "src/main.cpp": MAIN}
        )

    def seeds(self, home=None):
        """The seeds in a MUD_HOME: each one's seed.json."""
        folder = (home or self.home) / "seeds"
        if not folder.is_dir():
            return []
        return [
            json.loads((path / "seed.json").read_text(encoding="utf-8"))
            for path in sorted(folder.iterdir())
            if (path / "seed.json").is_file()
        ]

    def usable(self, home=None):
        return [seed for seed in self.seeds(home) if "refused" not in seed]

    def test_a_project_without_dependencies_makes_no_seed(self):
        # Making a seed costs more than the one configure it would save.
        proj = self.make_project(
            "solo",
            {
                "mud.toml": '[package]\nname = "solo"\nversion = "0.1.0"\ncpp = 20\n',
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(self.seeds(), [])
        self.assertEqual(list((proj / ".mud").rglob("mud-seed*")), [])

    def test_seeded_and_unseeded_builds_give_the_same_results(self):
        leaf_url, _ = self.lib_repo("basic-leaf")
        proj = self.app(leaf_url)

        seeded = self.mud("-v", "run", cwd=proj)
        self.assertOk(seeded)
        self.assertTrue(seeded.out.endswith("43\n"), msg=seeded.out)
        # No configure refused the seed, and the check made CMake say nothing.
        self.assertNotIn("mud-seed.cmake", seeded.out + seeded.err)
        # The dependency, its probe and the project share one seed: the same compilers, CMake
        # and toolchain text.
        self.assertEqual(len(self.seeds()), 1, msg=self.seeds())
        self.assertEqual(len(self.usable()), 1, msg=self.seeds())
        build = proj / ".mud" / "build" / "dev"
        # The project's configure took it: CMake loaded the seeded C++ compiler file, the one
        # language the project enables.
        loaded = list(build.glob("CMakeFiles/*/mud-seed-loaded.txt"))
        self.assertEqual(len(loaded), 1, msg=loaded)
        self.assertEqual(
            sorted(loaded[0].read_text(encoding="utf-8").split()),
            ["CMakeCXXCompiler.cmake"],
        )
        seeded_cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
        seeded_commands = (build / "compile_commands.json").read_text(encoding="utf-8")
        seeded_entries = [
            (entry.path.name, entry.meta) for entry in self.entries("basic-leaf")
        ]
        self.assertEqual(len(seeded_entries), 1)

        # The same with the escape hatch, in a fresh home.
        other_home = self.tmp / "home-without-seeds"
        other_home.mkdir()
        env = self.env()
        env["MUD_HOME"] = str(other_home)
        env["MUD_NO_SEED"] = "1"
        shutil.rmtree(proj / ".mud")
        unseeded = self.mud("run", cwd=proj, env=env)
        self.assertOk(unseeded)
        self.assertEqual(unseeded.out, "43\n")
        self.assertEqual(self.seeds(other_home), [])

        def normalized(text, home):
            return text.replace(str(home), "<home>")

        unseeded_entries = []
        for folder in sorted((other_home / "store").glob("basic-leaf-*")):
            meta = json.loads((folder / ".mud-meta.json").read_text(encoding="utf-8"))
            unseeded_entries.append((folder.name, meta))
        # The same entry key, and the same probe result.
        self.assertEqual(
            normalized(json.dumps(unseeded_entries, sort_keys=True), other_home),
            normalized(json.dumps(seeded_entries, sort_keys=True), self.home),
        )
        # The same cache, which the leak checks read, and the same compile commands.
        self.assertEqual(
            normalized((build / "CMakeCache.txt").read_text(encoding="utf-8"), other_home),
            normalized(seeded_cache, self.home),
        )
        self.assertEqual(
            normalized((build / "compile_commands.json").read_text(encoding="utf-8"), other_home),
            normalized(seeded_commands, self.home),
        )

    def test_another_toolchain_or_cmake_is_not_given_the_seed(self):
        leaf_url, _ = self.lib_repo("basic-leaf")
        proj = self.app(leaf_url)
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(len(self.usable()), 1, msg=self.seeds())

        # Another C++ standard is another toolchain file text.
        (proj / "mud.toml").write_text(manifest(leaf_url, cpp=17), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))
        self.assertEqual(len(self.usable()), 2, msg=self.seeds())

        # Another CMake: the same one behind another path.
        if os.name != "nt":
            real = shutil.which(self.env()["MUD_CMAKE"]) if "MUD_CMAKE" in self.env() else None
            if real:
                wrapper = self.tmp / "other-cmake" / "cmake"
                wrapper.parent.mkdir()
                wrapper.write_text(f'#!/bin/sh\nexec "{real}" "$@"\n', encoding="utf-8")
                wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
                env = self.env()
                env["MUD_CMAKE"] = str(wrapper)
                shutil.rmtree(self.home / "store")
                shutil.rmtree(proj / ".mud")
                self.assertOk(self.mud("build", cwd=proj, env=env))
                self.assertEqual(len(self.usable()), 3, msg=self.seeds())
        keys = [seed["key"] for seed in self.seeds()]
        self.assertEqual(len(keys), len(set(keys)))

    def test_library_that_changes_detection_before_project_is_detected_afresh(self):
        leaf_url, _ = self.lib_repo("basic-leaf")
        listfile = (self.tmp / "libs" / "basic-leaf" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit(
            "basic-leaf",
            {
                "CMakeLists.txt": listfile.replace(
                    "project(", 'set(CMAKE_CXX_FLAGS "-DMUD_SEED_TEST")\nproject(', 1
                )
            },
        )
        proj = self.app(leaf_url, rev=rev)
        ran = self.mud("-v", "run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "43\n")
        # The seed's check stopped the dependency's configure, which mud ran again unseeded.
        self.assertIn("the compiler seed does not apply", ran.err)
        self.assertIn("CMAKE_CXX_FLAGS=-DMUD_SEED_TEST", ran.err)
        self.assertIn("compiler identification", ran.err)
