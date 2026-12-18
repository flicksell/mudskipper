"""End-to-end interception tests: optional find_package, order independence, warnings, promotion."""

import unittest
from pathlib import Path

import mudtest
from mudtest import MudTestCase


def _toml_str(value):
    escaped = str(value).replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def _entry_metas(entries):
    if isinstance(entries, dict):
        items = list(entries.values())
    else:
        items = list(entries)
    metas = []
    for item in items:
        if isinstance(item, dict):
            metas.append(item)
        elif isinstance(item, tuple) and len(item) == 2 and isinstance(item[1], dict):
            metas.append(item[1])
        elif hasattr(item, "meta") and isinstance(item.meta, dict):
            metas.append(item.meta)
        else:
            raise AssertionError(f"unexpected entry shape from self.entries(): {item!r}")
    return metas


def _parse_lock_packages(lock_path):
    text = Path(lock_path).read_text(encoding="utf-8")
    try:
        import tomllib

        return {pkg["name"]: pkg for pkg in tomllib.loads(text).get("package", [])}
    except ImportError:
        packages = {}
        current = None
        for raw_line in text.splitlines():
            line = raw_line.strip()
            if line == "[[package]]":
                current = {}
            elif current is not None and "=" in line:
                key, val = [part.strip() for part in line.split("=", 1)]
                if val.startswith('"') and val.endswith('"'):
                    current[key] = val[1:-1]
                if "name" in current:
                    packages[current["name"]] = current
        return packages


@mudtest.without_dependencies_on_windows
class InterceptOptional(MudTestCase):
    def test_optional_refused_when_absent_and_satisfied_when_in_root(self):
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        cons_url, cons_rev = self.lib_repo("ix-opt-consumer")
        self.registry(
            {
                "ix-opt-dep": {
                    "version": "1.0.0",
                    "git": dep_url,
                    "rev": dep_rev,
                    "find": ["IxOptDep"],
                },
                "ix-opt-consumer": {
                    "version": "1.0.0",
                    "git": cons_url,
                    "rev": cons_rev,
                    "find": ["IxOptConsumer"],
                },
            }
        )

        # Project 1 does not name ix-opt-dep -> optional lookup is refused.
        proj_without = self.make_project(
            "opt-without",
            {
                "mud.toml": (
                    '[package]\nname = "opt-without"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-consumer = "1.0.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    "int main() { std::cout << ix_opt_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run1 = self.mud("run", cwd=proj_without)
        self.assertOk(run1)
        self.assertEqual(run1.out.strip(), "1000", msg=repr(run1))
        self.assertEqual(_entry_metas(self.entries("ix-opt-dep")), [])
        lock1 = _parse_lock_packages(proj_without / "mud.lock")
        self.assertNotIn("ix-opt-dep", lock1)

        metas_without = _entry_metas(self.entries("ix-opt-consumer"))
        self.assertEqual(len(metas_without), 1)
        meta_without = metas_without[0]
        self.assertEqual(meta_without["deps"], {})
        self.assertIn("IxOptDep", meta_without["optional_not_found"])

        # Project 2 in the SAME MUD_HOME names ix-opt-dep -> optional lookup is satisfied
        # with a distinct store entry (recorded resolution from Project 1 is not reused).
        proj_with = self.make_project(
            "opt-with",
            {
                "mud.toml": (
                    '[package]\nname = "opt-with"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-consumer = "1.0.0"\n'
                    'ix-opt-dep = "1.0.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    "int main() { std::cout << ix_opt_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run2 = self.mud("run", cwd=proj_with)
        self.assertOk(run2)
        self.assertEqual(run2.out.strip(), "1077", msg=repr(run2))

        dep_metas = _entry_metas(self.entries("ix-opt-dep"))
        self.assertEqual(len(dep_metas), 1)
        dep_key = dep_metas[0]["key"]

        metas_all = _entry_metas(self.entries("ix-opt-consumer"))
        self.assertEqual(len(metas_all), 2)
        metas_with = [m for m in metas_all if m["key"] != meta_without["key"]]
        self.assertEqual(len(metas_with), 1)
        meta_with = metas_with[0]
        self.assertEqual(meta_with["deps"], {"ix-opt-dep": dep_key})
        self.assertNotIn("IxOptDep", meta_with["optional_not_found"])

    def test_optional_result_identical_regardless_of_dependency_order(self):
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        cons_url, cons_rev = self.lib_repo("ix-opt-consumer")
        self.registry(
            {
                "ix-opt-dep": {
                    "version": "1.0.0",
                    "git": dep_url,
                    "rev": dep_rev,
                    "find": ["IxOptDep"],
                },
                "ix-opt-consumer": {
                    "version": "1.0.0",
                    "git": cons_url,
                    "rev": cons_rev,
                    "find": ["IxOptConsumer"],
                },
            }
        )

        main_cpp = (
            "#include <iostream>\n"
            '#include "ix_opt_consumer.hpp"\n'
            "int main() { std::cout << ix_opt_consumer_value() << '\\n'; return 0; }\n"
        )
        proj_ab = self.make_project(
            "order-ab",
            {
                "mud.toml": (
                    '[package]\nname = "order-ab"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-consumer = "1.0.0"\n'
                    'ix-opt-dep = "1.0.0"\n'
                ),
                "src/main.cpp": main_cpp,
            },
        )
        proj_ba = self.make_project(
            "order-ba",
            {
                "mud.toml": (
                    '[package]\nname = "order-ba"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-dep = "1.0.0"\n'
                    'ix-opt-consumer = "1.0.0"\n'
                ),
                "src/main.cpp": main_cpp,
            },
        )

        # Run each order in its own fresh MUD_HOME so neither shares store state,
        # then verify both produce the exact same output and build key.
        home_ab = self.tmp / "home-ab"
        home_ba = self.tmp / "home-ba"
        home_ab.mkdir()
        home_ba.mkdir()

        env_ab = self.env()
        env_ab["MUD_HOME"] = str(home_ab)
        run_ab = self.mud("run", cwd=proj_ab, env=env_ab)
        self.assertOk(run_ab)
        self.assertEqual(run_ab.out.strip(), "1077", msg=repr(run_ab))

        env_ba = self.env()
        env_ba["MUD_HOME"] = str(home_ba)
        run_ba = self.mud("run", cwd=proj_ba, env=env_ba)
        self.assertOk(run_ba)
        self.assertEqual(run_ba.out.strip(), "1077", msg=repr(run_ba))

        # Re-run both in the shared self.home to verify they resolve to a single shared entry.
        self.assertOk(self.mud("run", cwd=proj_ab))
        second = self.mud("run", cwd=proj_ba)
        self.assertOk(second)
        self.assertEqual(second.out.strip(), "1077", msg=repr(second))
        self.assertNotIn("Building ix-opt-consumer", second.err, msg=repr(second))
        self.assertEqual(len(_entry_metas(self.entries("ix-opt-consumer"))), 1)

    def test_dev_dependency_is_not_a_root_name_for_optional_lookup(self):
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        cons_url, cons_rev = self.lib_repo("ix-opt-consumer")
        self.registry(
            {
                "ix-opt-dep": {
                    "version": "1.0.0",
                    "git": dep_url,
                    "rev": dep_rev,
                    "find": ["IxOptDep"],
                },
                "ix-opt-consumer": {
                    "version": "1.0.0",
                    "git": cons_url,
                    "rev": cons_rev,
                    "find": ["IxOptConsumer"],
                },
            }
        )
        proj = self.make_project(
            "dev-not-root",
            {
                "mud.toml": (
                    '[package]\nname = "dev-not-root"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-consumer = "1.0.0"\n\n'
                    "[dev-dependencies]\n"
                    'ix-opt-dep = "1.0.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    "int main() { std::cout << ix_opt_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1000", msg=repr(run))

        metas = _entry_metas(self.entries("ix-opt-consumer"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["deps"], {})
        self.assertIn("IxOptDep", metas[0]["optional_not_found"])

    def test_optional_in_graph_only_transitively_refused_with_warning(self):
        dep_url, dep_rev = self.lib_repo("ix-opt-dep")
        opt_cons_url, opt_cons_rev = self.lib_repo("ix-opt-consumer")
        req_cons_url, req_cons_rev = self.lib_repo("ix-req-optdep")
        self.registry(
            {
                "ix-opt-dep": {
                    "version": "1.0.0",
                    "git": dep_url,
                    "rev": dep_rev,
                    "find": ["IxOptDep"],
                },
                "ix-opt-consumer": {
                    "version": "1.0.0",
                    "git": opt_cons_url,
                    "rev": opt_cons_rev,
                    "find": ["IxOptConsumer"],
                },
                "ix-req-optdep": {
                    "version": "1.0.0",
                    "git": req_cons_url,
                    "rev": req_cons_rev,
                    "find": ["IxReqOptDep"],
                },
            }
        )
        proj = self.make_project(
            "transitive-opt-warn",
            {
                "mud.toml": (
                    '[package]\nname = "transitive-opt-warn"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    'ix-opt-consumer = "1.0.0"\n'
                    'ix-req-optdep = "1.0.0"\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    '#include "ix_req_optdep.hpp"\n'
                    "int main() {\n"
                    "    std::cout << ix_opt_consumer_value() << ' ' << ix_req_optdep_value() << '\\n';\n"
                    "    return 0;\n"
                    "}\n"
                ),
            },
        )

        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        warnings = [line for line in build.err.splitlines() if line.startswith("warning: ")]
        self.assertTrue(
            any("ix-opt-consumer" in w and "ix-opt-dep" in w for w in warnings),
            msg=f"expected warning naming ix-opt-consumer and ix-opt-dep\n{build!r}",
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1000 2077", msg=repr(run))

        opt_metas = _entry_metas(self.entries("ix-opt-consumer"))
        self.assertEqual(len(opt_metas), 1)
        self.assertEqual(opt_metas[0]["deps"], {})
        self.assertIn("IxOptDep", opt_metas[0]["optional_not_found"])

    def test_optional_lookup_promoted_after_fatal_error(self):
        base_url, base_rev = self.lib_repo("ix-base")
        prom_url, prom_rev = self.lib_repo("ix-opt-promote")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
            }
        )
        proj = self.make_project(
            "promote-proj",
            {
                "mud.toml": (
                    '[package]\nname = "promote-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-opt-promote = {{ git = {_toml_str(prom_url)}, rev = {_toml_str(prom_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_promote.hpp"\n'
                    "int main() { std::cout << ix_opt_promote_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        build = self.mud("build", cwd=proj)
        self.assertOk(build)
        warnings = [line for line in build.err.splitlines() if line.startswith("warning: ")]
        self.assertTrue(
            any(
                "ix-opt-promote" in w
                and "ix-base" in w
                and "guess" in w.lower()
                for w in warnings
            ),
            msg=f"expected promotion warning naming ix-opt-promote, ix-base, and guess\n{build!r}",
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "401", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        prom_metas = _entry_metas(self.entries("ix-opt-promote"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(prom_metas), 1)
        self.assertEqual(prom_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})
        self.assertNotIn("IxBase", prom_metas[0]["optional_not_found"])

        lock = _parse_lock_packages(proj / "mud.lock")
        self.assertIn("ix-base", lock)


if __name__ == "__main__":
    unittest.main()
