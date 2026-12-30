"""End-to-end interception tests: build environment isolation, decoys, and leak checks."""

import json
import shutil
import subprocess
import sys
import unittest
from pathlib import Path

from mudtest import FIXTURES, MudTestCase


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


class InterceptIsolationAndLeaks(MudTestCase):
    def _install_decoy(self):
        env = self.env()
        cmake = env.get("MUD_CMAKE") or "cmake"
        ninja = env.get("MUD_NINJA") or "ninja"
        decoy_build = self.tmp / "decoy-build"
        decoy_prefix = self.tmp / "decoy-prefix"
        subprocess.run(
            [
                cmake,
                "-S",
                str(FIXTURES / "libs" / "ix-decoy"),
                "-B",
                str(decoy_build),
                "-G",
                "Ninja",
                f"-DCMAKE_MAKE_PROGRAM={ninja}",
                f"-DCMAKE_INSTALL_PREFIX={decoy_prefix}",
                "-DCMAKE_INSTALL_LIBDIR=lib",
            ],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        subprocess.run(
            [cmake, "--build", str(decoy_build)],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        subprocess.run(
            [cmake, "--install", str(decoy_build)],
            check=True,
            capture_output=True,
            text=True,
            env=env,
        )
        return decoy_prefix.resolve()

    def _polluted_env(self, decoy):
        env = self.env()
        env["CMAKE_PREFIX_PATH"] = str(decoy)
        env["CMAKE_INCLUDE_PATH"] = str(decoy / "include")
        env["CMAKE_LIBRARY_PATH"] = str(decoy / "lib")
        env["CPATH"] = str(decoy / "include")
        env["LIBRARY_PATH"] = str(decoy / "lib")
        env["PKG_CONFIG_PATH"] = str(decoy / "lib" / "pkgconfig")
        env["IxBase_ROOT"] = str(decoy)
        env["IxBase_DIR"] = str(decoy / "lib" / "cmake" / "IxBase")
        env["IxOptDep_ROOT"] = str(decoy)
        env["IxOptDep_DIR"] = str(decoy / "lib" / "cmake" / "IxOptDep")
        env["CFLAGS"] = f"-I{decoy / 'include'}"
        env["CXXFLAGS"] = f"-I{decoy / 'include'}"
        env["LDFLAGS"] = f"-L{decoy / 'lib'}"
        return env

    def test_decoy_in_user_environment_is_never_used(self):
        decoy = self._install_decoy()
        base_url, base_rev = self.lib_repo("ix-base")
        probe_url, probe_rev = self.lib_repo("ix-env-probe")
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
            "env-isolation",
            {
                "mud.toml": (
                    '[package]\nname = "env-isolation"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-env-probe = {{ git = {_toml_str(probe_url)}, rev = {_toml_str(probe_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_env_probe.hpp"\n'
                    "int main() { std::cout << ix_env_probe_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        env = self._polluted_env(decoy)
        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "101", msg=repr(run))

        probe_metas = _entry_metas(self.entries("ix-env-probe"))
        base_metas = _entry_metas(self.entries("ix-base"))
        self.assertEqual(len(probe_metas), 1)
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(probe_metas[0]["deps"], {"ix-base": base_metas[0]["key"]})

    def test_decoy_never_satisfies_optional_lookup(self):
        decoy = self._install_decoy()
        cons_url, cons_rev = self.lib_repo("ix-opt-consumer")
        self.registry({})
        proj = self.make_project(
            "opt-decoy",
            {
                "mud.toml": (
                    '[package]\nname = "opt-decoy"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-opt-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_opt_consumer.hpp"\n'
                    "int main() { std::cout << ix_opt_consumer_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        env = self._polluted_env(decoy)
        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1000", msg=repr(run))

        metas = _entry_metas(self.entries("ix-opt-consumer"))
        self.assertEqual(len(metas), 1)
        self.assertIn("IxOptDep", metas[0]["optional_not_found"])

    def test_cache_leak_check_catches_bare_find_library(self):
        decoy = self._install_decoy()
        leak_url, leak_rev = self.lib_repo("ix-leak-cache")
        self.registry({})
        proj = self.make_project(
            "leak-cache-proj",
            {
                "mud.toml": (
                    '[package]\nname = "leak-cache-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-cache = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f"options = {{ IX_LEAK_SEARCH_DIR = {_toml_str(decoy.as_posix())} }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-leak-cache`", err, msg=repr(failed))
        self.assertIn((decoy / "lib").as_posix(), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-leak-cache")), [])

    def test_header_leak_check_catches_external_include(self):
        decoy = self._install_decoy()
        leak_url, leak_rev = self.lib_repo("ix-leak-header")
        self.registry({})
        proj = self.make_project(
            "leak-header-proj",
            {
                "mud.toml": (
                    '[package]\nname = "leak-header-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-header = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f'options = {{ IX_LEAK_INC_DIR = {_toml_str(decoy / "include")} }} }}\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-leak-header`", err, msg=repr(failed))
        self.assertIn(str(decoy / "include" / "ix_decoy_only.hpp"), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-leak-header")), [])

    @unittest.skipUnless(sys.platform == "win32", "the DIA SDK is Visual Studio's")
    def test_the_dia_sdk_is_the_platforms(self):
        """DXC: its headers and its library come with Visual Studio, and are in the build key."""
        url, rev = self.lib_repo("ix-dia-sdk")
        self.registry({})
        proj = self.make_project(
            "dia-proj",
            {
                "mud.toml": (
                    '[package]\nname = "dia-proj"\nversion = "0.1.0"\n\n[dependencies]\n'
                    f"ix-dia-sdk = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n"
                ),
                "src/main.cpp": '#include "ix_dia_sdk.hpp"\n'
                "int main() { return ix_dia_sdk_has_source() ? 0 : 1; }\n",
            },
        )
        self.assertOk(self.mud("run", cwd=proj))
        [meta] = _entry_metas(self.entries("ix-dia-sdk"))
        self.assertTrue(any(note["path"].endswith("/diaguids.lib") for note in meta["system_paths"]), msg=repr(meta))
        # What the key asks the machine for.
        records = [json.loads(file.read_text(encoding="utf-8")) for file in (self.home / "resolved").glob("ix-dia-sdk-*.json")]
        self.assertEqual(len(records), 1, msg=repr(records))
        self.assertTrue(any(name.endswith("/diaguids.lib") for name in records[0][0]["machine"]), msg=repr(records))

    def test_a_program_of_a_library_may_link_the_machine(self):
        """Nothing that a consumer links comes from there: it is a note in the entry's record."""
        decoy = self._install_decoy()
        linked = min(file for file in (decoy / "lib").iterdir() if file.suffix in (".a", ".lib"))
        url, _ = self.lib_repo("ix-leak-header")
        lists = (FIXTURES / "libs" / "ix-leak-header" / "CMakeLists.txt").read_text(encoding="utf-8")
        rev = self.lib_commit(
            "ix-leak-header",
            {
                "CMakeLists.txt": lists
                + 'add_executable(player player.cpp)\ntarget_link_libraries(player PRIVATE "${PLAYER_LINKS}")\n'
                "install(TARGETS player)\n",
                "player.cpp": "int main() { return 0; }\n",
            },
        )
        self.registry({})
        proj = self.make_project(
            "player-proj",
            {
                "mud.toml": (
                    '[package]\nname = "player-proj"\nversion = "0.1.0"\n\n[dependencies]\n'
                    f"ix-leak-header = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, "
                    f"options = {{ PLAYER_LINKS = {_toml_str(linked.as_posix())} }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        self.assertOk(self.mud("build", cwd=proj))
        [meta] = _entry_metas(self.entries("ix-leak-header"))
        # Only linkers on Linux tell CMake what they read.
        if sys.platform == "linux":
            self.assertEqual(meta["programs_link"], [{"entry": "player", "path": linked.as_posix()}])

    def test_installed_files_leak_check_catches_cmake_export(self):
        decoy = self._install_decoy()
        leak_url, leak_rev = self.lib_repo("ix-leak-installed")
        leaked_dir = decoy / "lib"
        self.registry({})
        proj = self.make_project(
            "leak-inst-cmake",
            {
                "mud.toml": (
                    '[package]\nname = "leak-inst-cmake"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-installed = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f"options = {{ IX_LEAK_EXPORT_PATH = {_toml_str(leaked_dir.as_posix())} }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-leak-installed`", err, msg=repr(failed))
        self.assertIn(leaked_dir.as_posix(), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-leak-installed")), [])

    def test_installed_files_leak_check_catches_pc_file(self):
        decoy = self._install_decoy()
        leak_url, leak_rev = self.lib_repo("ix-leak-installed")
        leaked_dir = decoy / "lib"
        self.registry({})
        proj = self.make_project(
            "leak-inst-pc",
            {
                "mud.toml": (
                    '[package]\nname = "leak-inst-pc"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-installed = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f"options = {{ IX_LEAK_EXPORT_PATH = {_toml_str(leaked_dir.as_posix())}, IX_LEAK_IN_PC = true }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-leak-installed`", err, msg=repr(failed))
        self.assertIn(leaked_dir.as_posix(), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-leak-installed")), [])

    def test_installed_files_check_ignores_non_cmake_pc_doc_files(self):
        decoy = self._install_decoy()
        leak_url, leak_rev = self.lib_repo("ix-leak-installed")
        leaked_dir = decoy / "lib"
        self.registry({})
        proj = self.make_project(
            "leak-inst-doc-ok",
            {
                "mud.toml": (
                    '[package]\nname = "leak-inst-doc-ok"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-installed = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f"options = {{ IX_LEAK_EXPORT_PATH = {_toml_str(leaked_dir)}, IX_LEAK_IN_DOC_ONLY = true }} }}\n"
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_leak_installed.hpp"\n'
                    "int main() { std::cout << ix_leak_installed_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "1203", msg=repr(run))

    def test_leak_check_fires_with_cc_cxx_clang(self):
        if not (shutil.which("clang") and shutil.which("clang++")):
            self.skipTest("clang/clang++ not on PATH")
        external_dir = Path("/usr/local")
        if not external_dir.is_dir():
            self.skipTest("/usr/local does not exist")

        leak_url, leak_rev = self.lib_repo("ix-leak-installed")
        self.registry({})
        proj = self.make_project(
            "leak-cc-clang",
            {
                "mud.toml": (
                    '[package]\nname = "leak-cc-clang"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-leak-installed = {{ git = {_toml_str(leak_url)}, rev = {_toml_str(leak_rev)}, '
                    f"options = {{ IX_LEAK_EXPORT_PATH = {_toml_str(external_dir)} }} }}\n"
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )

        env = self.env()
        env["CC"] = "clang"
        env["CXX"] = "clang++"

        failed = self.mud("build", cwd=proj, env=env)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-leak-installed`", err, msg=repr(failed))
        self.assertIn(str(external_dir), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-leak-installed")), [])


class NestedCMakeBuilds(MudTestCase):
    """A build that starts CMake itself (ExternalProject_Add of a local folder), as
    transmission does: the nested configure gets mud's generator, Ninja and toolchain file,
    and the leak checks see what it found."""

    def _ep_project(self, name, options=""):
        url, rev = self.lib_repo("ix-external-project")
        self.registry({})
        return self.make_project(
            name,
            {
                "mud.toml": (
                    f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f"ix-external-project = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}"
                    f"{options} }}\n"
                ),
                "src/main.cpp": (
                    "#include <cstdio>\n#include <ix_external_project.h>\n"
                    "int main() {\n"
                    '  std::printf("toolchain=%s\\ngenerator=%s\\ncompiler=%s\\n", '
                    "ix_ep_toolchain(), ix_ep_generator(), ix_ep_c_compiler());\n"
                    "  return 0;\n}\n"
                ),
            },
        )

    @staticmethod
    def _printed(out):
        return dict(line.split("=", 1) for line in out.splitlines() if "=" in line)

    def test_a_dependency_builds_local_vendored_code_with_external_project(self):
        proj = self._ep_project("ep-proj")
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        printed = self._printed(run.out)
        self.assertEqual(printed.get("generator"), "Ninja", msg=repr(run))
        toolchain = Path(printed.get("toolchain", ""))
        self.assertEqual(toolchain.parent.resolve(), (self.home / "toolchain").resolve(), msg=repr(run))
        text = toolchain.read_text(encoding="utf-8")
        self.assertIn(f'set(CMAKE_C_COMPILER "{printed.get("compiler")}")', text, msg=repr(run))

    def test_the_leak_checks_see_a_nested_build(self):
        decoy = InterceptIsolationAndLeaks._install_decoy(self)
        proj = self._ep_project(
            "ep-leak-proj", f", options = {{ IX_EP_SEARCH_DIR = {_toml_str(decoy.as_posix())} }}"
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-external-project` picked up", err, msg=repr(failed))
        self.assertIn((decoy / "lib").as_posix(), err, msg=repr(failed))
        self.assertEqual(_entry_metas(self.entries("ix-external-project")), [])

    def test_a_wrapped_project_builds_local_vendored_code_with_external_project(self):
        proj = self.project("wrapped/external-project")
        self.isolate(proj)
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        printed = self._printed(run.out)
        self.assertEqual(printed.get("generator"), "Ninja", msg=repr(run))
        toolchain = proj / ".mud" / "toolchain" / "dev.cmake"
        self.assertEqual(printed.get("toolchain"), toolchain.as_posix(), msg=repr(run))
        text = toolchain.read_text(encoding="utf-8")
        self.assertIn(f'set(CMAKE_C_COMPILER "{printed.get("compiler")}")', text, msg=repr(run))


if __name__ == "__main__":
    unittest.main()
