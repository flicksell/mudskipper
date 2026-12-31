"""End-to-end tests for `mud help <topic>` and `mud help --all` (cli.md, `mud help`)."""

from mudtest import MudTestCase

TOPICS = ("dependencies", "errors", "existing-cmake", "from-machine", "manifest", "platforms", "recipes")


class HelpTopicsTest(MudTestCase):
    def test_every_topic_is_listed_and_printed_on_stdout(self):
        listing = self.mud("help")
        self.assertOk(listing)
        pages = []
        for topic in TOPICS:
            with self.subTest(topic=topic):
                self.assertIn(f"\n  {topic} ", listing.out)
                res = self.mud("help", topic)
                self.assertOk(res)
                self.assertEqual(res.err, "", msg=repr(res))
                self.assertTrue(res.out.startswith(f"{topic}: "), msg=repr(res))
                self.assertTrue(30 <= len(res.out.splitlines()) <= 80, msg=repr(res))
                pages.append(res.out)
        every = self.mud("help", "--all")
        self.assertOk(every)
        self.assertEqual(every.out, "\n".join(pages))

    def test_the_manifest_page_names_every_table(self):
        page = self.mud("help", "manifest").out
        for table in ("[package]", "[build]", "[lib]", "[[bin]]", "[[test]]", "[dependencies]",
                      "[dev-dependencies]", "[overrides]", "[cmake]"):
            self.assertIn(table, page)

    def test_an_unknown_topic_and_a_misplaced_all_are_usage_errors(self):
        for args in (("help", "frobnicate"), ("help", "--all", "errors"), ("build", "--all")):
            with self.subTest(args=args):
                res = self.mud(*args)
                self.assertExit(res, 2)
                self.assertErrorFormat(res)
                self.assertEqual(res.out, "")
