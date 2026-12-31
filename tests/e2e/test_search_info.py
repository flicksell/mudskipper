"""End-to-end tests for `mud search` and `mud info` (cli.md, `mud search` and `mud info`)."""

from mudtest import MudTestCase

REV = "0123456789abcdef0123456789abcdef01234567"


class SearchInfoTest(MudTestCase):
    def setUp(self):
        super().setUp()
        self.registry(
            {
                "alpha": {"version": "1.2.0", "git": "https://example.org/team/alpha",
                          "tag": "v1.2.0", "rev": REV, "find": ["AlphaLib"]},
                "beta": {"version": "2.0", "url": "https://example.org/beta-2.0.tar.gz",
                         "sha256": "a" * 64},
            }
        )

    def test_search_prints_one_line_per_match_on_stdout(self):
        res = self.mud("search", "ALPHALIB")
        self.assertOk(res)
        self.assertEqual(res.out, "alpha  1.2.0  cmake     https://example.org/team/alpha\n")
        self.assertEqual(res.err, "")
        self.assertEqual(len(self.mud("search").out.splitlines()), 2)
        nothing = self.mud("search", "nothing")
        self.assertOk(nothing)
        self.assertEqual(nothing.out, "")
        self.assertIn("warning: no library in the index matches `nothing`", nothing.err)

    def test_the_scheme_and_the_host_of_a_url_match_nothing(self):
        for text in ("http", "HTTPS", "example", "org"):
            with self.subTest(text):
                self.assertEqual(self.mud("search", text).out, "")
        self.assertEqual(len(self.mud("search", "team").out.splitlines()), 1)
        for text in ("https://example.org/team/alpha", "example.org/team"):
            with self.subTest(text):
                self.assertTrue(self.mud("search", text).out.startswith("alpha "))

    def test_several_words_are_all_looked_for_anywhere(self):
        for words in (("alphalib", "team"), ("TEAM alphalib",)):
            with self.subTest(words):
                res = self.mud("search", *words)
                self.assertOk(res)
                self.assertTrue(res.out.startswith("alpha "), msg=repr(res))
        nothing = self.mud("search", "alphalib", "beta")
        self.assertEqual(nothing.out, "")
        self.assertIn("matches `alphalib beta`", nothing.err)

    def test_the_built_in_index_is_searchable(self):
        env = self.env()
        env.pop("MUD_REGISTRY")
        res = self.mud("search", "fmtlib", env=env)
        self.assertOk(res)
        self.assertTrue(res.out.startswith("fmt "), msg=repr(res))

    def test_info_shows_the_entry_and_the_project_pin(self):
        proj = self.make_project("proj", {"src/main.cpp": "int main() {}\n"})
        (proj / "mud.toml").write_text(
            '[package]\nname = "proj"\nversion = "0.1.0"\n\n[dependencies]\nalpha = "1"\n',
            encoding="utf-8",
        )
        self.assertOk(self.mud("add", "beta", "--dev", cwd=proj))
        res = self.mud("info", "beta", cwd=proj)
        self.assertOk(res)
        self.assertTrue(res.out.startswith("beta 2.0\n"), msg=repr(res))
        self.assertIn("  source    url https://example.org/beta-2.0.tar.gz\n", res.out)
        self.assertIn("  table     [dev-dependencies] of mud.toml\n", res.out)
        self.assertIn("  pinned    2.0, in mud.lock\n", res.out)
        alpha = self.mud("info", "alpha", cwd=proj)
        self.assertIn("  find      alpha, AlphaLib\n", alpha.out)
        self.assertIn("  pinned    not yet: the next build pins it\n", alpha.out)

    def test_info_keeps_its_longest_label_and_the_value_apart(self):
        self.registry({"gamma": {"version": "1.0", "git": "https://example.org/gamma", "rev": REV,
                                 "find": ["Gamma"], "module-only": ["Gamma"]}})
        res = self.mud("info", "gamma")
        self.assertOk(res)
        self.assertIn("\n  module-only  Gamma\n", res.out)

    def test_info_of_an_unknown_name_is_a_usage_error_with_a_guess(self):
        res = self.mud("info", "alphalib")
        self.assertExit(res, 2)
        _, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("mud info alpha", help_line)
        self.assertEqual(res.out, "")
