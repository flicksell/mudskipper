"""End-to-end tests of packages that define no target unless asked for components
(interception.md, "Components")."""

import unittest

import mudtest
from mudtest import MudTestCase


def _toml_str(value):
    escaped = str(value).replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


MAIN = (
    "#include <iostream>\n"
    "{include}\n"
    "int main() {{ std::cout << {call} << '\\n'; return {call} == {value} ? 0 : 1; }}\n"
)


@mudtest.without_dependencies_on_windows
class InterceptComponents(MudTestCase):
    def _index(self, **extra):
        if not hasattr(self, "_repo"):
            self._repo = self.lib_repo("ix-components")
        url, rev = self._repo
        entries = {
            "ix-components": {"version": "1.0.0", "git": url, "rev": rev, "find": ["IxComps"]},
        }
        entries["ix-components"].update(extra)
        return entries

    def test_components_are_discovered_and_asked_for(self):
        self.registry(self._index())
        proj = self.make_project(
            "components-proj",
            {
                "mud.toml": (
                    '[package]\nname = "components-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-components = { targets = ["IxComps::Core"] }\n'
                ),
                "src/main.cpp": MAIN.format(
                    include='#include "ix_components.hpp"', call="ixc_core_value()", value=20
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertIn("20", run.out)

        (entry,) = self.entries("ix-components")
        (package,) = entry.meta["packages"]
        self.assertEqual(package["find"], "IxComps")
        # Extra loads Core too; each target still belongs to the component it is named after.
        self.assertEqual(
            {t["name"]: t.get("component") for t in package["targets"]},
            {"IxComps::Core": "Core", "IxComps::Extra": "Extra"},
        )
        deps = (proj / ".mud" / "gen" / "mud-deps.cmake").read_text(encoding="utf-8")
        self.assertIn('find_package("IxComps" CONFIG REQUIRED COMPONENTS "Core")', deps)

    def test_hook_asks_for_components_when_loading_a_closure(self):
        user_url, user_rev = self.lib_repo("ix-components-user")
        entries = self._index()
        entries["ix-components-user"] = {
            "version": "1.0.0",
            "git": user_url,
            "rev": user_rev,
            "find": ["IxCompsUser"],
        }
        self.registry(entries)
        proj = self.make_project(
            "components-closure-proj",
            {
                "mud.toml": (
                    '[package]\nname = "components-closure-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-components-user = "*"\n'
                ),
                "src/main.cpp": MAIN.format(
                    include='#include "ix_components_user.hpp"', call="ixc_user_value()", value=43
                ),
            },
        )
        # IxCompsUserConfig.cmake needs IxComps::Extra loaded, which the hook does by asking
        # IxComps for every component it has.
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertIn("43", run.out)

    def test_components_setting_when_the_files_name_none(self):
        self.registry(self._index(options={"IXC_ONE_FILE": True}))
        proj = self.make_project(
            "components-setting-proj",
            {
                "mud.toml": (
                    '[package]\nname = "components-setting-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-components = { targets = ["IxComps::Extra"] }\n'
                ),
                "src/main.cpp": MAIN.format(
                    include='#include "ix_components.hpp"', call="ixc_extra_value()", value=42
                ),
            },
        )
        # IxCompsTargets.cmake names no component, so there is nothing to discover.
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("installs no usable CMake package", err)
        self.assertIn("`components`", help_line)

        self.registry(self._index(options={"IXC_ONE_FILE": True}, components=["Core", "Extra"]))
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertIn("42", run.out)
        deps = (proj / ".mud" / "gen" / "mud-deps.cmake").read_text(encoding="utf-8")
        self.assertIn('find_package("IxComps" CONFIG REQUIRED COMPONENTS', deps)


if __name__ == "__main__":
    unittest.main()
