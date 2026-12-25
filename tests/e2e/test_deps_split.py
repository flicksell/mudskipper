"""End-to-end tests of libraries split over several packages, as Qt is, of what a library took
from the platform found again when it is loaded, and of packages that hold no library
(interception.md, "A library split over several packages")."""

import unittest

from mudtest import FIXTURES, MudTestCase

MAIN = "#include <iostream>\n#include \"{header}\"\nint main() {{ std::cout << {call}() << '\\n'; }}\n"


# As Qt's config files: the one above the components adds the folder of its modules to the path, once
# (`if(NOT Qt6_FOUND)`), and a component that needs one of them counts on it.
ABOVE = "include(CMakeFindDependencyMacro)\nif(NOT Split_FOUND)\n  find_dependency(Split)\nendif()\n"
AS_QT = {
    "split-base": {
        "cmake/SplitguiConfig.cmake": ABOVE + "find_dependency(SplitPlatform)\n"
        "find_dependency(Splitcore)\n"
        'include("${CMAKE_CURRENT_LIST_DIR}/SplitguiTargets.cmake")\n'
    },
    "split-part": {
        # A module the base has, one it has itself, and a component that needs the base's too.
        "cmake/SplitpartConfig.cmake": ABOVE + "find_dependency(SplitPlatform)\n"
        "find_dependency(SplitExtras)\nfind_dependency(Splitgui)\n"
        'include("${CMAKE_CURRENT_LIST_DIR}/SplitpartTargets.cmake")\n'
    },
}


class DepsSplit(MudTestCase):
    def index(self, *libs, changed={}, **extra):
        """The index of the fixture libraries `libs`; `extra` adds keys by name with `_` for `-`,
        and `changed` has files to write over a library's own."""
        finds = {
            "split-base": ["Split", "Splitcore", "Splitgui", "Splitlost"],
            "split-part": ["Splitpart"],
            "modules-only": ["ModulesOnly"],
        }
        targets = {"split-base": ["Split::gui"]}
        entries = {}
        for lib in libs:
            url, rev = self.lib_repo(lib)
            if lib in changed:
                rev = self.lib_commit(lib, changed[lib])
            entries[lib] = {"version": "1.0.0", "git": url, "rev": rev}
            if lib in finds:
                entries[lib]["find"] = finds[lib]
            if lib in targets:
                entries[lib]["targets"] = targets[lib]
            entries[lib].update(extra.get(lib.replace("-", "_"), {}))
        self.registry(entries)

    def native(self, dependencies, header, call):
        return self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                + dependencies,
                "src/main.cpp": MAIN.format(header=header, call=call),
            },
        )

    def wrapped(self, dependencies, cmake):
        return self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[cmake]\n'
                'root = "CMakeLists.txt"\n\n[dependencies]\n' + dependencies,
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\n" + cmake,
                "main.cpp": MAIN.format(header="split_part.hpp", call="split_part_value"),
            },
        )

    def test_a_platform_package_found_by_its_own_module_is_found_again(self):
        self.index("split-base")
        proj = self.native('split-base = "1.0.0"\n', "split_base.hpp", "split_gui_value")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "42")
        (entry,) = self.entries("split-base")
        self.assertIn("SplitPlatform", entry.meta["own_lookups"])
        # The names of its dependencies are data: nothing is called broken for that.
        self.assertEqual([b["find"] for b in entry.meta["broken_configs"]], ["Splitlost"])

    def test_a_target_whose_package_does_not_load_says_what_it_lacks(self):
        self.index("split-base")
        proj = self.native(
            'split-base = { targets = ["Split::lost"] }\n', "split_base.hpp", "split_core_value"
        )
        run = self.mud("build", cwd=proj)
        self.assertFailed(run)
        message, _ = self.assertErrorFormat(run)
        self.assertIn("does not export the target `Split::lost`", message)
        self.assertIn(
            "Its CMake package Splitlost does not load: Splitlost could not be found because "
            "dependency SplitNowhere could not be found",
            message,
        )

    def test_a_project_with_a_part_that_needs_the_modules_of_the_base(self):
        self.index("split-base", "split-part", changed=AS_QT)
        both = 'split-base = "1.0.0"\nsplit-part = "1.0.0"\n'
        use = "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE Split::part)\n"
        # Nothing of what mud loaded before is on the project's path. Its own lookup of the part
        # puts the folder there, as it would have without mud.
        clean = (
            "if(DEFINED CMAKE_MODULE_PATH)\n"
            '  message(FATAL_ERROR "the path is ${CMAKE_MODULE_PATH}")\nendif()\n'
        )
        there = (
            'if(NOT CMAKE_MODULE_PATH MATCHES "^${CMAKE_SOURCE_DIR}/own;.*lib/cmake/Split$")\n'
            '  message(FATAL_ERROR "the path is ${CMAKE_MODULE_PATH}")\nendif()\n'
        )
        proj = self.wrapped(
            both,
            clean + "set(CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/own)\n"
            "find_package(Splitpart REQUIRED)\n" + there + use,
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "142")

        (proj / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\n"
            + clean + "find_package(Split REQUIRED COMPONENTS core part)\n" + use,
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=proj))

    def check_library(self, look_up):
        """A library built against both, as qttools is against qtbase and qtsvg."""
        text = (FIXTURES / "libs/split-user/CMakeLists.txt").read_text(encoding="utf-8")
        text = text.replace("find_package(Split REQUIRED COMPONENTS core part)", look_up)
        self.assertIn(look_up, text)
        changed = {"split-user": {"CMakeLists.txt": text}, **AS_QT}
        self.index("split-base", "split-part", "split-user", changed=changed)
        proj = self.native('split-user = "1.0.0"\n', "split_user.hpp", "split_user_value")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1142")

    def test_a_library_with_a_part_that_needs_the_modules_of_the_base(self):
        self.check_library("find_package(Split REQUIRED COMPONENTS core part)")

    def test_a_library_that_looks_up_the_part_alone(self):
        self.check_library("find_package(Splitpart REQUIRED)")

    def test_a_library_that_needs_a_part_gets_it(self):
        self.index("split-base", "split-part", "split-user")
        proj = self.native('split-user = "1.0.0"\n', "split_user.hpp", "split_user_value")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1142")
        (user,) = self.entries("split-user")
        self.assertEqual(sorted(user.meta["deps"]), ["split-base", "split-part"])

    def test_a_project_that_lacks_a_part_is_told_which_package_to_add(self):
        self.index("split-base", "split-part")
        cmake = (
            "find_package(Split REQUIRED COMPONENTS core part)\n"
            "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE Split::part)\n"
        )
        proj = self.wrapped('split-base = "1.0.0"\n', cmake)
        run = self.mud("build", cwd=proj)
        self.assertFailed(run)
        message, help_line = self.assertErrorFormat(run, require_help=True)
        self.assertIn("requires `Split` with components core, part", message)
        self.assertIn("Failed to find the component part", run.err)
        self.assertEqual(help_line, "  help: add what it lacks with: mud add split-part")
        self.assertIn("Missing `Splitpart` (find_package): mud add split-part", run.err)

        self.assertOk(self.mud("add", "split-part", cwd=proj))
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "142")

    def test_a_part_that_nothing_links_is_used_by_its_component(self):
        self.index("split-base", "split-part")
        cmake = (
            "find_package(Split REQUIRED COMPONENTS core {part})\n"
            "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE Split::core)\n"
        )
        proj = self.wrapped(
            'split-base = "1.0.0"\nsplit-part = "1.0.0"\n', cmake.format(part="part")
        )
        main = MAIN.format(header="split_base.hpp", call="split_core_value")
        (proj / "main.cpp").write_text(main)
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertNotIn("nothing in the project's build uses it", build.err)
        self.assertNotIn("nothing in the project's build", self.mud("status", cwd=proj).out)

        text = (proj / "CMakeLists.txt").read_text()
        (proj / "CMakeLists.txt").write_text(text.replace("core part", "core"))
        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        self.assertIn(
            "`split-part` is in mud.toml, but nothing in the project's build uses it", build.err
        )

    def test_a_package_of_cmake_modules_alone(self):
        self.index("modules-only")
        proj = self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n'
                '[cmake]\nroot = "CMakeLists.txt"\n\n[dependencies]\nmodules-only = "1.0.0"\n',
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\n"
                "find_package(ModulesOnly REQUIRED NO_MODULE)\n"
                "list(APPEND CMAKE_MODULE_PATH ${MODULES_ONLY_PATH})\n"
                "include(ModulesOnlyValue)\nmodules_only_value(value)\n"
                "add_executable(app main.cpp)\n"
                "target_compile_definitions(app PRIVATE VALUE=${value})\n",
                "main.cpp": "#include <iostream>\nint main() { std::cout << VALUE << '\\n'; }\n",
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "77")
        (entry,) = self.entries("modules-only")
        self.assertEqual([p["targets"] for p in entry.meta["packages"]], [[]])
        # A project whose CMake mud writes has nothing to link from it, and builds.
        native = self.make_project(
            "native",
            {
                "mud.toml": '[package]\nname = "native"\nversion = "0.1.0"\n\n'
                '[dependencies]\nmodules-only = "1.0.0"\n',
                "src/main.cpp": "int main() {}\n",
            },
        )
        self.assertOk(self.mud("run", cwd=native))

    def test_a_cmake_library_that_names_its_deps(self):
        self.index("split-base", "bare-find", bare_find={"deps": ["split-base"]})
        proj = self.native('bare-find = "1.0.0"\n', "bare_find.hpp", "bare_find_value")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "45")
        (entry,) = self.entries("bare-find")
        self.assertEqual(sorted(entry.meta["deps"]), ["split-base"])

    def test_a_configure_that_writes_into_its_source_is_no_reason_to_guess(self):
        self.lib_repo("src-writes")
        rev = self.lib_commit(
            "src-writes",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(srcwrites C)\n"
                "find_package(Splitcore QUIET)\n"
                # The error names the optional lookup.
                'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/data/Splitcore.txt" "x")\n'
                "add_library(srcwrites STATIC srcwrites.c)\n"
                "target_include_directories(srcwrites PUBLIC include)\n"
                "install(TARGETS srcwrites ARCHIVE DESTINATION lib)\n"
                "install(DIRECTORY include/ DESTINATION include)\n"
            },
        )
        url, base = self.lib_repo("split-base")
        self.registry(
            {
                "src-writes": {
                    "version": "1.0.0",
                    "git": (self.tmp / "libs" / "src-writes").as_uri(),
                    "rev": rev,
                },
                "split-base": {"version": "1.0.0", "git": url, "rev": base,
                               "find": ["Split", "Splitcore"]},
            }
        )
        proj = self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n'
                '[dependencies]\nsrc-writes = "1.0.0"\n',
                "src/main.cpp": "int main() {}\n",
            },
        )
        run = self.mud("build", cwd=proj)
        self.assertOk(run)
        self.assertNotIn("guessing", run.err)
        self.assertEqual(self.entries("split-base"), [])


if __name__ == "__main__":
    unittest.main()
