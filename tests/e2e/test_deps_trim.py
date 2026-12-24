"""End-to-end tests for trimming (interception.md, "Trimming"): a dependency's own tests,
examples, docs and tools are switched off after its first configure pass; `options` and
`trim = false` keep them."""

import json

from mudtest import MudTestCase

MAIN = (
    "#include <cstdio>\n"
    '#include "trim_extras.hpp"\n'
    'int main() { std::printf("%d\\n", trim_extras_feature()); return 0; }\n'
)
TRIMMED = "TRIMX_BUILD_EXAMPLES=OFF, TRIMX_BUILD_TESTS=OFF, TRIMX_DISABLE_DOCS=ON"


def manifest(name, dep):
    return (
        f'[package]\nname = "{name}"\nversion = "0.1.0"\ncpp = 20\n'
        f"\n[dependencies]\ntrim-extras = {dep}\n"
    )


class TrimTest(MudTestCase):
    def project_with(self, name, dep):
        return self.make_project(name, {"mud.toml": manifest(name, dep), "src/main.cpp": MAIN})

    def trimming_lines(self, res):
        return [line.strip() for line in res.err.splitlines() if line.strip().startswith("Trimming")]

    def test_extras_are_switched_off_and_the_rest_is_left(self):
        url, _ = self.lib_repo("trim-extras")
        proj = self.project_with("trim_app", f'{{ git = "{url}", tag = "v1" }}')
        res = self.mud("run", "-v", cwd=proj)
        self.assertOk(res)
        # The feature option is untouched; the tests' lookup, which no package answers, and the
        # examples, which do not compile, are gone.
        self.assertEqual(res.out, "1\n", msg=repr(res))
        self.assertEqual(self.trimming_lines(res), [f"Trimming trim-extras v1: {TRIMMED}"], msg=repr(res))

        [entry] = self.entries("trim-extras")
        self.assertFalse(list(entry.path.rglob("README.txt")), msg="the docs were installed")
        # A tool whose helpstring says it is a generator is kept.
        self.assertTrue(list((entry.path / "bin").glob("trimx-gen*")), msg="the generator is missing")

        # What was switched is recorded with the dependency set, so the next project finds the
        # entry without configuring.
        records = [json.loads(path.read_text(encoding="utf-8")) for path in (self.home / "resolved").glob("trim-extras-*.json")]
        self.assertEqual(
            [record["trimmed"] for file in records for record in file],
            [{"TRIMX_BUILD_EXAMPLES": "OFF", "TRIMX_BUILD_TESTS": "OFF", "TRIMX_DISABLE_DOCS": "ON"}],
        )
        again = self.project_with("trim_again", f'{{ git = "{url}", tag = "v1" }}')
        res2 = self.mud("run", cwd=again)
        self.assertOk(res2)
        self.assertEqual(res2.out, "1\n", msg=repr(res2))
        self.assertNotIn("Resolving", res2.err, msg=repr(res2))
        self.assertNotIn("Building trim-extras", res2.err, msg=repr(res2))
        self.assertEqual(len(self.entries("trim-extras")), 1)

    def test_an_option_the_user_set_wins(self):
        url, _ = self.lib_repo("trim-extras")
        proj = self.project_with(
            "trim_user", f'{{ git = "{url}", tag = "v1", options = {{ TRIMX_DISABLE_DOCS = false }} }}'
        )
        res = self.mud("run", "-v", cwd=proj)
        self.assertOk(res)
        self.assertEqual(
            self.trimming_lines(res),
            ["Trimming trim-extras v1: TRIMX_BUILD_EXAMPLES=OFF, TRIMX_BUILD_TESTS=OFF"],
            msg=repr(res),
        )
        [entry] = self.entries("trim-extras")
        self.assertTrue(list(entry.path.rglob("README.txt")), msg="the docs the user asked for are missing")

    def test_trim_false_keeps_the_library_defaults(self):
        url, _ = self.lib_repo("trim-extras")
        proj = self.project_with("trim_off", f'{{ git = "{url}", tag = "v1", trim = false }}')
        res = self.mud("build", "-v", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res)
        self.assertIn("TrimxTestFramework", res.err, msg=repr(res))
        self.assertEqual(self.trimming_lines(res), [], msg=repr(res))
