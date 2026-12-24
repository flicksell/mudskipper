"""End-to-end tests for `mud test`."""

from mudtest import MudTestCase


class TestCommandTest(MudTestCase):
    def test_passing_tests_exit_0(self):
        proj = self.project("app-lib-test")

        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertStatusLine(res, "Testing")

    def test_failing_test_exits_1_and_shows_output(self):
        proj = self.project("failing-test")

        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("EXPECTED_TEST_FAILURE_MARKER", res.out + res.err, msg=repr(res))

    def test_name_filter_runs_selected_tests_only(self):
        proj = self.project("failing-test")
        (proj / "tests" / "ok_one.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")
        (proj / "tests" / "ok_two.cpp").write_text("int main() { return 0; }\n", encoding="utf-8")

        # Running all tests fails because `fail` runs.
        res_all = self.mud("test", cwd=proj)
        self.assertExit(res_all, 1)

        # Filtering to a single passing test succeeds.
        res_one = self.mud("test", "ok_one", cwd=proj)
        self.assertOk(res_one)

        # Filtering to multiple passing tests succeeds without running `fail`.
        res_two = self.mud("test", "ok_one", "ok_two", cwd=proj)
        self.assertOk(res_two)

        # Filtering to the failing test fails and shows its output.
        res_fail = self.mud("test", "fail", cwd=proj)
        self.assertExit(res_fail, 1)
        self.assertIn("EXPECTED_TEST_FAILURE_MARKER", res_fail.out + res_fail.err, msg=repr(res_fail))

    def test_no_tests_exits_0_with_status_line(self):
        proj = self.project("exe-only")

        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertTrue(res.err.strip(), msg=f"expected status line on stderr\n{res!r}")

    def test_the_tests_a_script_adds(self):
        proj = self.project("exe-only")
        (proj / "build.cmake").write_text(
            "add_test(NAME extra COMMAND ${CMAKE_COMMAND} -E false)\n", encoding="utf-8"
        )
        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("Testing 1 test\n", res.err)
        self.assertIn("extra", res.out)
        self.assertExit(self.mud("test", "extra", cwd=proj), 1)
        missing = self.mud("test", "other", cwd=proj)
        self.assertExit(missing, 2)
        self.assertErrorFormat(missing, require_help=True)

    def test_runs_from_subdirectory(self):
        proj = self.project("app-lib-test")
        res = self.mud("test", cwd=proj / "src")
        self.assertOk(res)
