from mudtest import MudTestCase


class Basics(MudTestCase):
    def test_version(self):
        result = self.mud("--version")
        self.assertOk(result)
        self.assertRegex(result.out, r"^mud \d+\.\d+\.\d+\n$")
