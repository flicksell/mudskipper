from mudtest import MudTestCase


class Basics(MudTestCase):
    def test_version(self):
        result = self.mud("--version")
        self.assertOk(result)
        self.assertRegex(
            result.out, r"^mud \d+\.\d+\.\d+ \(([0-9a-f]{12} )?(x86_64|aarch64)-[a-z0-9_-]+\)\n$")
