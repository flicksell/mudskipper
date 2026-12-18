from cxtest import CxTestCase


class Basics(CxTestCase):
    def test_version(self):
        result = self.cx("--version")
        self.assertOk(result)
        self.assertRegex(result.out, r"^cx \d+\.\d+\.\d+\n$")
