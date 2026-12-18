"""What wrapped mode detects and reports: docs/contracts/wrapped.md, "Checks before configuring"
and "The toolchain check"."""

from mudtest import MudTestCase

TOP = "cmake_minimum_required(VERSION 3.20)\n"


class WrappedErrors(MudTestCase):
    def build(self, name, cmakelists):
        proj = self.make_project(name, {"CMakeLists.txt": cmakelists, "main.cpp": "int main() {}\n"})
        return proj, self.mud("build", cwd=proj)

    def test_own_toolchain_file_before_project(self):
        proj = self.project("wrapped/own-toolchain")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            "error: `CMakeLists.txt` sets CMAKE_TOOLCHAIN_FILE before project(), which would "
            "replace mud's toolchain file",
        )
        self.assertIn("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)", help_line)
        # Found before anything was configured.
        self.assertFalse((proj / ".mud" / "build").exists())

    def test_guarded_toolchain_file_is_fine(self):
        proj = self.project("wrapped/own-toolchain")
        cmakelists = proj / "CMakeLists.txt"
        text = cmakelists.read_text(encoding="utf-8")
        cmakelists.write_text(
            text.replace("set(CMAKE_TOOLCHAIN_FILE", "if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)\n  set(CMAKE_TOOLCHAIN_FILE", 1)
            .replace("toolchain.cmake\")\n", "toolchain.cmake\")\nendif()\n", 1),
            encoding="utf-8",
        )
        self.assertOk(self.mud("build", cwd=proj))

    def test_toolchain_file_replaced_from_an_included_file(self):
        proj = self.project("wrapped/own-toolchain")
        cmakelists = proj / "CMakeLists.txt"
        text = cmakelists.read_text(encoding="utf-8")
        cmakelists.write_text(
            text.replace(
                'set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/toolchain.cmake")',
                "include(cmake/indirect.cmake)",
            ),
            encoding="utf-8",
        )
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            f"error: the project replaced mud's toolchain file with `{proj.as_posix()}/cmake/toolchain.cmake`",
        )
        self.assertIn("if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)", help_line)
        # Fixed, it builds: the report of the failed configure is not left behind.
        cmakelists.write_text(text.replace("set(CMAKE_TOOLCHAIN_FILE", "set(UNUSED"), encoding="utf-8")
        self.assertOk(self.mud("build", cwd=proj))

    def test_compiler_set_before_project(self):
        _, res = self.build("compiler", TOP + "set(CMAKE_CXX_COMPILER g++)\nproject(x CXX)\n")
        self.assertExit(res, 2)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(
            message,
            "error: `CMakeLists.txt` sets CMAKE_CXX_COMPILER before project(), which would "
            "replace mud's compiler",
        )

    def test_no_project_call(self):
        _, res = self.build("no-project", TOP + "add_executable(x main.cpp)\n")
        self.assertExit(res, 2)
        message, _ = self.assertErrorFormat(res, require_help=True)
        self.assertEqual(message, "error: `CMakeLists.txt` has no project() call")

    def test_minimum_version_newer_than_muds_cmake(self):
        _, res = self.build("too-new", "cmake_minimum_required(VERSION 99.1...99.5)\nproject(x CXX)\n")
        self.assertExit(res, 1)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertRegex(
            message, r"^error: `CMakeLists\.txt` requires CMake 99\.1 or newer, and mud's CMake is \d+\.\d+"
        )
        self.assertIn("MUD_CMAKE", help_line)

    def test_an_old_minimum_version_still_configures(self):
        proj, res = self.build(
            "old-minimum",
            "cmake_minimum_required(VERSION 2.8)\nproject(old CXX)\nadd_executable(old main.cpp)\n",
        )
        self.assertOk(res)

    def test_a_failed_configure_of_the_project_is_reported(self):
        _, res = self.build("broken", TOP + 'project(x CXX)\nmessage(FATAL_ERROR "broken on purpose")\n')
        self.assertExit(res, 1)
        message, _ = self.assertErrorFormat(res)
        self.assertEqual(message, "error: configuring `broken` failed")
        self.assertIn("broken on purpose", res.err, msg=repr(res))
