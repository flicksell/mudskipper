"""Real libraries from the built-in index, fetched from their hosts (docs/contracts/testing.md:
the network-marked smoke tests). Skipped unless MUD_TEST_NETWORK=1."""

import mudtest
from mudtest import MudTestCase


class RealLibraryTest(MudTestCase):
    """`mud add <name>` from the built-in index, then `mud build` and `mud run`."""

    def build_and_run(self, names, includes, use):
        proj = self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n',
                "src/main.cpp": "".join(f"#include {header}\n" for header in includes)
                + f"int main() {{ {use} }}\n",
            },
        )
        for name in names:
            self.assertOk(self.mud("add", name, cwd=proj))
        built = self.mud("build", cwd=proj)
        if built.code != 0:
            # What the dependency build printed: the log is kept when a build fails.
            logs = "".join(
                f"\n--- {log}\n{log.read_text(encoding='utf-8', errors='replace')[-20000:]}"
                for log in sorted((self.home / "build").glob("*.log"))
            )
            self.fail(f"{built!r}{logs}")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        return ran

    @mudtest.network
    def test_fmt(self):
        ran = self.build_and_run(
            ["fmt"], ["<fmt/format.h>"], 'fmt::print("{}\\n", fmt::format("{}", 42)); return 0;'
        )
        self.assertEqual(ran.out.strip(), "42")

    @mudtest.network
    def test_spdlog_with_its_own_fmt_dependency(self):
        # The index builds spdlog against an external fmt, which mud builds as a dependency of it.
        ran = self.build_and_run(
            ["spdlog"],
            ["<spdlog/spdlog.h>", "<cstdio>"],
            'spdlog::info("hello {}", 42); std::puts("ok"); return 0;',
        )
        self.assertIn("ok", ran.out)

    @mudtest.network
    def test_fmt_and_zlib_as_shared_libraries(self):
        asked = "options = { BUILD_SHARED_LIBS = true }"
        proj = self.make_project("app", {
            "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n\n[dependencies]\n'
                        f'fmt = {{ version = "*", {asked} }}\nzlib = {{ version = "*", {asked} }}\n',
            "src/main.cpp": "#include <fmt/format.h>\n#include <zlib.h>\n"
                            'int main() { fmt::print("{} {}\\n", 42, zlibVersion() != nullptr); }\n'})
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "42 true\n")
        for name in ("fmt", "zlib"):
            (entry,) = self.entries(name)
            self.assertTrue([p for p in entry.path.rglob("*") if p.suffix in (".so", ".dylib", ".dll")])
