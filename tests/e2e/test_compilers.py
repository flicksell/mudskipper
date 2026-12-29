"""The compiler subset: the paths that depend on the compiler a project is built with
(docs/compilers.md). It runs with whatever compiler CC and CXX name, or the system's; the
Compilers workflow runs it once per compiler, through compilers.py.

    python3 tests/e2e/run.py --mud build/mud --file test_compilers.py

Environment:
    MUD_TEST_NETWORK=1          also build fmt and spdlog from the built-in index
    MUD_TEST_OTHER_CC, _CXX     a second compiler, for switching compilers in one project
    MUD_TEST_EXPECT             what mud must detect: "<id> <version prefix> <stdlib>",
                                e.g. "GNU 13. libstdc++"; "*" for any version
    MUD_COMPILER_REPORT         a folder: what was detected is written there as identity.json
"""

import json
import os
import re
import sys
import unittest
from pathlib import Path

import mudtest
from mudtest import MudTestCase

OS = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")

# What `mud -v` prints about the compiler it detected (toolchain/compiler.cpp, describe()).
DETECTED = re.compile(
    r"compiler: C\+\+ (?P<id>\S+) (?P<version>\S+) \((?P<stdlib>[^,]+), (?P<frontend>\S+) front end\)"
    r" (?P<cxx>.+); C (?P<c_id>\S+) (?P<c_version>\S+) (?P<cc>.+?)(?:; SDK (?P<sdk>\S+))?$",
    re.MULTILINE,
)


def cmake_compiler_facts(build_dir, language):
    """What CMake found out about the compiler of `language` ("CXX" or "C") when it configured
    build_dir: the variables of CMakeFiles/<version>/CMake<language>Compiler.cmake."""
    facts = {}
    for path in sorted(Path(build_dir, "CMakeFiles").glob(f"*/CMake{language}Compiler.cmake")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for name in ("COMPILER_ID", "COMPILER_VERSION", "COMPILER_ARCHITECTURE_ID", "SIMULATE_ID",
                     "COMPILER_FRONTEND_VARIANT", "LIBRARY_ARCHITECTURE", "COMPILER_TARGET"):
            match = re.search(rf'^set\(CMAKE_{language}_{name} "([^"]*)"\)', text, re.MULTILINE)
            if match:
                facts[name] = match.group(1)
    return facts


def other_compiler_env(env):
    """`env` with CC and CXX set to the second compiler, or None when none is given."""
    cc, cxx = os.environ.get("MUD_TEST_OTHER_CC"), os.environ.get("MUD_TEST_OTHER_CXX")
    if not cc or not cxx:
        return None
    return {**env, "CC": cc, "CXX": cxx}


def write_report(name, value):
    folder = os.environ.get("MUD_COMPILER_REPORT")
    if folder:
        Path(folder).mkdir(parents=True, exist_ok=True)
        Path(folder, name).write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


class CompilerSubset(MudTestCase):
    def new(self, *args):
        """`mud new <args>` in the temporary folder; returns the project folder."""
        self.assertOk(self.mud("new", *args))
        return self.tmp / args[0]

    def build_dir(self, proj, profile="dev"):
        return proj / ".mud" / "build" / profile

    def test_detects_the_compiler(self):
        proj = self.new("ident")
        built = self.mud("-v", "build", cwd=proj)
        self.assertOk(built)
        detected = DETECTED.search(built.err)
        self.assertIsNotNone(detected, msg=f"no compiler line in `mud -v build`\n{built!r}")
        found = detected.groupdict()
        cxx = cmake_compiler_facts(self.build_dir(proj), "CXX")
        c = cmake_compiler_facts(self.build_dir(proj), "C")
        write_report("identity.json", {"mud": found, "cmake": {"CXX": cxx, "C": c}})

        # mud's names are CMake's; CMake's AppleClang version has the build number added.
        self.assertEqual(found["id"], cxx.get("COMPILER_ID"), msg=f"{found} {cxx}")
        self.assertTrue(cxx.get("COMPILER_VERSION", "").startswith(found["version"]), msg=f"{found} {cxx}")
        expected_frontend = "msvc" if cxx.get("COMPILER_FRONTEND_VARIANT") == "MSVC" else "gnu"
        self.assertEqual(found["frontend"], expected_frontend, msg=f"{found} {cxx}")
        expect = os.environ.get("MUD_TEST_EXPECT", "").split()
        if expect:
            self.assertEqual(found["id"], expect[0], msg=repr(found))
            if len(expect) > 1 and expect[1] != "*":
                self.assertTrue(found["version"].startswith(expect[1]), msg=repr(found))
            if len(expect) > 2:
                self.assertEqual(found["stdlib"], expect[2], msg=repr(found))

    def test_application(self):
        proj = self.new("hello")
        self.assertOk(self.mud("build", cwd=proj))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out.strip(), "Hello from hello!", msg=repr(ran))
        self.assertOk(self.mud("test", cwd=proj))

    def test_library(self):
        proj = self.new("adder", "--lib")
        self.assertOk(self.mud("build", cwd=proj))
        tested = self.mud("test", cwd=proj)
        self.assertOk(tested)

    def test_c_project(self):
        proj = self.project("c-project")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out.strip(), "sum=5 stdc=201710", msg=repr(ran))
        self.assertOk(self.mud("test", cwd=proj))

    def test_profiles_and_warning_flags(self):
        # Every warning flag mud passes, as errors: the compiler must know them all, and the
        # dev and release profiles must give it the flags of their build types.
        proj = self.make_project(
            "profiles",
            {
                "mud.toml": '[package]\nname = "profiles"\nversion = "0.1.0"\n\n'
                '[build]\nwarnings = "all"\nwarnings-as-errors = true\n',
                "src/main.cpp": "#include <cstdio>\n"
                "int main() {\n"
                "#ifdef NDEBUG\n"
                '  std::puts("release");\n'
                "#else\n"
                '  std::puts("dev");\n'
                "#endif\n"
                "  return 0;\n"
                "}\n",
            },
        )
        dev = self.mud("run", cwd=proj)
        self.assertOk(dev)
        self.assertEqual(dev.out.strip(), "dev", msg=repr(dev))
        release = self.mud("run", "--release", cwd=proj)
        self.assertOk(release)
        self.assertEqual(release.out.strip(), "release", msg=repr(release))

        def command(profile):
            entries = json.loads((self.build_dir(proj, profile) / "compile_commands.json").read_text(encoding="utf-8"))
            [entry] = [e for e in entries if e["file"].replace("\\", "/").endswith("src/main.cpp")]
            return entry.get("command") or " ".join(entry["arguments"])

        dev_command, release_command = command("dev"), command("release")
        self.assertRegex(dev_command, r"(^| )(-g|/Zi|/Z7|-Zi|-Z7)( |$)")
        self.assertNotIn("NDEBUG", dev_command)
        self.assertRegex(release_command, r"(^| )(-O[123s]|/O2|-O2)( |$)")
        self.assertIn("NDEBUG", release_command)

    def test_sources_recipe(self):
        url, rev = self.lib_repo("be-sources")
        self.registry({
            "be-sources": {
                "version": "1.2.0",
                "git": url,
                "rev": rev,
                "build": "sources",
                "sources": {
                    "files": ["src/*.c"],
                    "include": ["include"],
                    "defines": ["BE_SOURCES_BASE=40"],
                    "linux": {"files": ["platform/linux.c"]},
                    "macos": {"files": ["platform/macos.c"]},
                    "windows": {"files": ["platform/windows.c"]},
                },
            }
        })
        proj = self.make_project(
            "use-sources",
            {
                "mud.toml": '[package]\nname = "use-sources"\nversion = "0.1.0"\n\n'
                '[dependencies]\nbe-sources = "1"\n',
                "src/main.cpp": '#include <iostream>\n#include "be_sources/answer.h"\n'
                "int main() { std::cout << be_sources_answer() << ' ' << be_sources_os() << '\\n'; }\n",
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out.strip(), f"42 {OS}", msg=repr(ran))

    def test_switching_compiler_builds_a_second_store_entry(self):
        other = other_compiler_env(self.env())
        if other is None:
            raise unittest.SkipTest("needs a second compiler in MUD_TEST_OTHER_CC and MUD_TEST_OTHER_CXX")
        url, _ = self.lib_repo("basic-leaf")
        proj = self.make_project(
            "switch",
            {
                "mud.toml": '[package]\nname = "switch"\nversion = "0.1.0"\n\n'
                f'[dependencies]\nbasic-leaf = {{ git = "{url}", tag = "v1" }}\n',
                "src/main.cpp": '#include <cstdio>\n#include "basic_leaf.hpp"\n'
                'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n',
            },
        )
        first = self.mud("run", cwd=proj)
        self.assertOk(first)
        self.assertEqual(first.out, "leaf=42\n", msg=repr(first))
        self.assertEqual(len(self.entries("basic-leaf")), 1)

        second = self.mud("run", cwd=proj, env=other)
        self.assertOk(second)
        self.assertEqual(second.out, "leaf=42\n", msg=repr(second))
        entries = self.entries("basic-leaf")
        self.assertEqual(len(entries), 2, msg=f"the other compiler reused the first entry\n{second!r}")
        self.assertEqual(len({entry.meta["key"] for entry in entries}), 2)

        # Back to the first compiler: its entry is still the one used.
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(len(self.entries("basic-leaf")), 2)

    def test_newest_language_standard(self):
        """Builds C++23 and C++26. A compiler without them must fail with mud's message about
        the standard, not with CMake's configure output; which ones it has goes into the
        report."""
        supported = {}
        for cpp in (23, 26):
            proj = self.make_project(
                f"cpp{cpp}",
                {
                    "mud.toml": f'[package]\nname = "cpp{cpp}"\nversion = "0.1.0"\ncpp = {cpp}\n',
                    "src/main.cpp": "int main() { return 0; }\n",
                },
            )
            built = self.mud("build", cwd=proj)
            supported[cpp] = built.code == 0
            if built.code != 0:
                error, help_line = self.assertErrorFormat(built, require_help=True)
                self.assertIn(f"`cpp = {cpp}` in mud.toml asks for C++{cpp}", error, msg=repr(built))
                self.assertNotIn("CMake Error", built.err, msg=repr(built))
                # With a library, whose configuration makes checks of its own that fail first.
                url, rev = self.lib_repo("basic-leaf")
                self.registry({"leaf": {"version": "1.0.0", "git": url, "rev": rev}})
                with open(proj / "mud.toml", "a", encoding="utf-8") as manifest:
                    manifest.write('\n[dependencies]\nleaf = { version = "1.0.0", cpp = 17 }\n')
                self.assertIn(f"asks for C++{cpp}", self.mud("build", cwd=proj).err)
        write_report("standards.json", supported)

    @mudtest.network
    def test_fmt_from_the_index(self):
        ran = self.build_and_run(["fmt"], ["<fmt/format.h>"], 'fmt::print("{}\\n", fmt::format("{}", 42)); return 0;')
        self.assertEqual(ran.out.strip(), "42")

    @mudtest.network
    def test_spdlog_with_its_own_dependency(self):
        ran = self.build_and_run(
            ["spdlog"],
            ["<spdlog/spdlog.h>", "<cstdio>"],
            'spdlog::info("hello {}", 42); std::puts("ok"); return 0;',
        )
        self.assertIn("ok", ran.out)

    def build_and_run(self, names, includes, use):
        proj = self.make_project(
            "app",
            {
                "mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n',
                "src/main.cpp": "".join(f"#include {header}\n" for header in includes) + f"int main() {{ {use} }}\n",
            },
        )
        for name in names:
            self.assertOk(self.mud("add", name, cwd=proj))
        built = self.mud("build", cwd=proj)
        if built.code != 0:
            logs = "".join(
                f"\n--- {log}\n{log.read_text(encoding='utf-8', errors='replace')[-20000:]}"
                for log in sorted((self.home / "build").glob("*.log"))
            )
            self.fail(f"{built!r}{logs}")
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        return ran
