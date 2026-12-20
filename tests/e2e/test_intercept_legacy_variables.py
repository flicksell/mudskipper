"""A find_package answered from the store gives the variables CMake's old Find modules set, and
the entry's `aliases` (docs/contracts/interception.md, "From the store")."""

from mudtest import MudTestCase

WRAPPED = '\n[cmake]\nroot = "CMakeLists.txt"\n'


class LegacyVariables(MudTestCase):
    def test_variables_and_aliases_of_a_config_file_that_sets_none(self):
        url, rev = self.lib_repo("alpha")
        self.registry(
            {
                "alpha": {
                    "version": "1.0.0",
                    "git": url,
                    "rev": rev,
                    "aliases": {"Legacy::Alpha": "alpha::alpha"},
                }
            }
        )
        proj = self.project("wrapped/legacy-vars")
        (proj / "mud.toml").write_text(
            '[package]\nname = "legacy-vars"\nversion = "0.1.0"\n'
            + WRAPPED
            + '\n[dependencies]\nalpha = "1"\n',
            encoding="utf-8",
        )
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "alpha_value() = 11, part_value() = 12\n", msg=repr(res))
