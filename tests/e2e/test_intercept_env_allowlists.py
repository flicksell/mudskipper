"""End-to-end interception tests: pkg-config, allowlists, old CMake, offline downloads, reserved options."""

import http.server
import shutil
import stat
import subprocess
import sys
import threading
import unittest
from pathlib import Path

from mudtest import MudTestCase

BUILD_ENV_PATH = "/usr/bin:/bin:/usr/sbin:/sbin"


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


def _start_recording_http_server():
    requests_seen = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            requests_seen.append(self.path)
            body = b"unexpected network payload\n"
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):  # noqa: A002
            pass

    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server, requests_seen


def _system_python3():
    candidate = shutil.which("python3", path=BUILD_ENV_PATH)
    if not candidate:
        return None
    try:
        probe = subprocess.run(
            [candidate, "--version"],
            capture_output=True,
            text=True,
            timeout=10,
        )
    except OSError:
        return None
    return candidate if probe.returncode == 0 else None


class InterceptEnvAndAllowlists(MudTestCase):
    def test_pkgconfig_records_dirs_and_sees_only_store(self):
        prov_url, prov_rev = self.lib_repo("ix-pc-provider")
        cons_url, cons_rev = self.lib_repo("ix-pc-consumer")
        self.registry(
            {
                "ix-pc-provider": {
                    "version": "1.0.0",
                    "git": prov_url,
                    "rev": prov_rev,
                    "find": ["IxPcProvider"],
                },
            }
        )

        # Plant a decoy .pc file in the user's PKG_CONFIG_PATH.
        decoy_pc_dir = self.tmp / "decoy-pc"
        decoy_pc_dir.mkdir()
        (decoy_pc_dir / "ix-decoy.pc").write_text(
            f"prefix={decoy_pc_dir}\n"
            "Name: ix-decoy\n"
            "Description: Decoy package\n"
            "Version: 9.9.9\n"
            "Libs: -lix_decoy\n",
            encoding="utf-8",
        )

        proj = self.make_project(
            "pc-proj",
            {
                "mud.toml": (
                    '[package]\nname = "pc-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-pc-consumer = {{ git = {_toml_str(cons_url)}, rev = {_toml_str(cons_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_pc_consumer.hpp"\n'
                    "int main() {\n"
                    '    std::cout << ix_pc_consumer_value() << " " << ix_pc_consumer_used_pkgconfig() << "\\n";\n'
                    "    return 0;\n"
                    "}\n"
                ),
            },
        )

        env = self.env()
        env["PKG_CONFIG_PATH"] = str(decoy_pc_dir)
        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)

        # macOS has no pkg-config of its own: mud provides one (interception.md).
        has_pkgconfig = sys.platform == "darwin" or bool(
            shutil.which("pkg-config", path=BUILD_ENV_PATH)
        )
        expected_pc_flag = "1" if has_pkgconfig else "0"
        self.assertEqual(run.out.strip(), f"3301 {expected_pc_flag}", msg=repr(run))

        prov_metas = _entry_metas(self.entries("ix-pc-provider"))
        cons_metas = _entry_metas(self.entries("ix-pc-consumer"))
        self.assertEqual(len(prov_metas), 1)
        self.assertEqual(len(cons_metas), 1)
        self.assertEqual(prov_metas[0]["pkgconfig_dirs"], ["lib/pkgconfig"])
        self.assertEqual(cons_metas[0]["deps"], {"ix-pc-provider": prov_metas[0]["key"]})

    def test_system_allowlist_threads_in_any_case(self):
        url, rev = self.lib_repo("ix-sys-threads")
        self.registry({})
        proj = self.make_project(
            "sys-threads",
            {
                "mud.toml": (
                    '[package]\nname = "sys-threads"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-sys-threads = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_sys_threads.hpp"\n'
                    "int main() { std::cout << ix_sys_threads_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "4401", msg=repr(run))

        metas = _entry_metas(self.entries("ix-sys-threads"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["deps"], {})
        self.assertIsInstance(metas[0]["system_paths"], list)

        # The system allowlist is compared without regard to case: lowercase 'threads' is
        # searched for as Threads, on every machine.
        (proj / "mud.toml").write_text(
            '[package]\nname = "sys-threads"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-sys-threads = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            "options = { IX_WRONG_CASE = true } }\n",
            encoding="utf-8",
        )
        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "4401", msg=repr(run))

    def test_tool_allowlist_git_records_tools_used_and_exact_case(self):
        url, rev = self.lib_repo("ix-tool-git")
        self.registry({})
        proj = self.make_project(
            "tool-git",
            {
                "mud.toml": (
                    '[package]\nname = "tool-git"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-tool-git = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_tool_git.hpp"\n'
                    "int main() { std::cout << ix_tool_git_exe() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        git_exe = run.out.strip()
        self.assertTrue(git_exe, msg=repr(run))
        if sys.platform == "win32":
            # FindGit also searches Git's install folders, which Windows has no fixed PATH for.
            self.assertEqual(Path(git_exe).stem.lower(), "git", msg=repr(run))
        else:
            self.assertTrue(
                any(git_exe.startswith(prefix + "/") for prefix in BUILD_ENV_PATH.split(":")),
                msg=f"expected git from build PATH ({BUILD_ENV_PATH}), got {git_exe!r}",
            )

        metas = _entry_metas(self.entries("ix-tool-git"))
        self.assertEqual(len(metas), 1)
        self.assertEqual(metas[0]["deps"], {})
        tools_used = metas[0]["tools_used"]
        self.assertIsInstance(tools_used, list)
        self.assertTrue(
            any(
                isinstance(t, dict)
                and "entry" in t
                and "path" in t
                and Path(t["path"]).stem == "git"
                for t in tools_used
            ),
            msg=f"expected git in tools_used metadata: {tools_used!r}",
        )

        # Tool allowlist is case-sensitive: lowercase 'git' is not allowlisted.
        (proj / "mud.toml").write_text(
            '[package]\nname = "tool-git"\nversion = "0.1.0"\n\n'
            "[dependencies]\n"
            f'ix-tool-git = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
            "options = { IX_WRONG_CASE = true } }\n",
            encoding="utf-8",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-tool-git`", err, msg=repr(failed))
        self.assertIn("git", err, msg=repr(failed))

    def test_tool_allowlist_python3_uses_pinned_system_interpreter(self):
        sys_python = _system_python3()
        if not sys_python:
            self.skipTest("no runnable python3 in /usr/bin:/bin:/usr/sbin:/sbin")

        url, rev = self.lib_repo("ix-tool-python")
        self.registry({})

        # Place a decoy python3 ahead of system PATH in the user's environment.
        fake_bin = self.tmp / "fake-bin"
        fake_bin.mkdir()
        fake_py = fake_bin / "python3"
        fake_py.write_text("#!/bin/sh\necho 'Python 3.99.0'\n", encoding="utf-8")
        fake_py.chmod(fake_py.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)

        proj = self.make_project(
            "tool-python",
            {
                "mud.toml": (
                    '[package]\nname = "tool-python"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-tool-python = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_tool_python.hpp"\n'
                    "int main() { std::cout << ix_tool_python_exe() << '\\n'; return 0; }\n"
                ),
            },
        )

        env = self.env()
        env["PATH"] = f"{fake_bin}:{env.get('PATH', '')}"
        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)
        py_exe = run.out.strip()
        self.assertTrue(py_exe, msg=repr(run))
        self.assertFalse(
            py_exe.startswith(str(fake_bin)),
            msg=f"must use pinned system python3, not decoy {py_exe!r}",
        )

    def test_package_that_needs_python_development_files_says_what_to_do(self):
        # As pybind11: its package looks up Python's development files, which mud has none of.
        url, rev = self.lib_repo("ix-python-dev")
        self.registry({})
        proj = self.make_project(
            "python-dev",
            {
                "mud.toml": (
                    '[package]\nname = "python-dev"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-python-dev = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)} }}\n'
                ),
                "src/main.cpp": "int main() { return 0; }\n",
            },
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        err, help_text = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-python-dev` installs no usable CMake package", err, msg=repr(failed))
        self.assertIn("Python's development files", err, msg=repr(failed))
        self.assertIn("scikit-build-core", help_text, msg=repr(failed))

    def test_very_old_cmake_minimum_required(self):
        base_url, base_rev = self.lib_repo("ix-base")
        leaf_url, leaf_rev = self.lib_repo("basic-leaf")
        old_url, old_rev = self.lib_repo("ix-old-cmake")
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "rev": base_rev,
                    "find": ["IxBase"],
                },
                "basic-leaf": {
                    "version": "1.0.0",
                    "git": leaf_url,
                    "rev": leaf_rev,
                    "find": ["IxOldMod"],
                },
            }
        )
        proj = self.make_project(
            "old-cmake-proj",
            {
                "mud.toml": (
                    '[package]\nname = "old-cmake-proj"\nversion = "0.1.0"\n\n'
                    "[dependencies]\n"
                    f'ix-old-cmake = {{ git = {_toml_str(old_url)}, rev = {_toml_str(old_rev)} }}\n'
                ),
                "src/main.cpp": (
                    "#include <iostream>\n"
                    '#include "ix_old_cmake.hpp"\n'
                    "int main() { std::cout << ix_old_cmake_value() << '\\n'; return 0; }\n"
                ),
            },
        )

        run = self.mud("run", cwd=proj)
        self.assertOk(run)
        self.assertEqual(run.out.strip(), "743", msg=repr(run))

        base_metas = _entry_metas(self.entries("ix-base"))
        leaf_metas = _entry_metas(self.entries("basic-leaf"))
        old_metas = _entry_metas(self.entries("ix-old-cmake"))
        self.assertEqual(len(base_metas), 1)
        self.assertEqual(len(leaf_metas), 1)
        self.assertEqual(len(old_metas), 1)
        self.assertEqual(
            old_metas[0]["deps"],
            {"ix-base": base_metas[0]["key"], "basic-leaf": leaf_metas[0]["key"]},
        )

    def test_file_download_during_configure_is_blocked_with_zero_requests(self):
        url, rev = self.lib_repo("ix-dl-file")
        self.registry({})
        server, requests_seen = _start_recording_http_server()
        try:
            port = server.server_address[1]
            dl_url = f"http://127.0.0.1:{port}/payload.txt"
            proj = self.make_project(
                "dl-file-proj",
                {
                    "mud.toml": (
                        '[package]\nname = "dl-file-proj"\nversion = "0.1.0"\n\n'
                        "[dependencies]\n"
                        f'ix-dl-file = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
                        f"options = {{ IX_DL_URL = {_toml_str(dl_url)} }} }}\n"
                    ),
                    "src/main.cpp": "int main() { return 0; }\n",
                },
            )

            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            err, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertIn("`ix-dl-file`", err, msg=repr(failed))
            # Named, with where it was asked for and what to do; never fetched: it has no hash.
            self.assertIn(f"mud stopped a download it made: {dl_url}, at CMakeLists.txt:11", err)
            self.assertIn("`options`", help_line, msg=repr(failed))
            self.assertEqual(requests_seen, [], msg=f"server received unexpected requests: {requests_seen!r}")
            self.assertEqual(_entry_metas(self.entries("ix-dl-file")), [])
        finally:
            server.shutdown()
            server.server_close()

    def test_fetchcontent_populate_during_configure_is_blocked_with_zero_requests(self):
        url, rev = self.lib_repo("ix-dl-fc-populate")
        self.registry({})
        server, requests_seen = _start_recording_http_server()
        try:
            port = server.server_address[1]
            dl_url = f"http://127.0.0.1:{port}/archive.tar.gz"
            proj = self.make_project(
                "dl-fc-pop-proj",
                {
                    "mud.toml": (
                        '[package]\nname = "dl-fc-pop-proj"\nversion = "0.1.0"\n\n'
                        "[dependencies]\n"
                        f'ix-dl-fc-populate = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
                        f"options = {{ IX_DL_URL = {_toml_str(dl_url)} }} }}\n"
                    ),
                    "src/main.cpp": "int main() { return 0; }\n",
                },
            )

            failed = self.mud("build", cwd=proj)
            self.assertExit(failed, 1)
            err, help_line = self.assertErrorFormat(failed, require_help=True)
            self.assertIn("`ix-dl-fc-populate`", err, msg=repr(failed))
            self.assertIn(
                f"`ix_unintercepted_pop` with FetchContent_Populate from {dl_url}, at "
                "CMakeLists.txt:20",
                err,
            )
            self.assertIn("`vendor`", help_line, msg=repr(failed))
            self.assertEqual(requests_seen, [], msg=f"server received unexpected requests: {requests_seen!r}")
            self.assertEqual(_entry_metas(self.entries("ix-dl-fc-populate")), [])
        finally:
            server.shutdown()
            server.server_close()

    def test_reserved_options_rejected_as_manifest_error(self):
        url, rev = self.lib_repo("ix-base")
        self.registry({})
        for opt_name in ("CMAKE_PREFIX_PATH", "CMAKE_INSTALL_PREFIX", "FETCHCONTENT_SOURCE_DIR_FOO"):
            with self.subTest(option=opt_name):
                proj = self.make_project(
                    f"reserved-{opt_name.lower()}",
                    {
                        "mud.toml": (
                            f'[package]\nname = "reserved-opt"\nversion = "0.1.0"\n\n'
                            "[dependencies]\n"
                            f'ix-base = {{ git = {_toml_str(url)}, rev = {_toml_str(rev)}, '
                            f'options = {{ {opt_name} = "bad" }} }}\n'
                        ),
                        "src/main.cpp": "int main() { return 0; }\n",
                    },
                )
                failed = self.mud("build", cwd=proj)
                self.assertExit(failed, 2)
                err, _ = self.assertErrorFormat(failed)
                self.assertIn(opt_name, err, msg=repr(failed))


if __name__ == "__main__":
    unittest.main()
