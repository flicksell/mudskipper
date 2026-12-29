"""End-to-end interception tests: pkg-config, allowlists, old CMake, offline downloads, reserved options."""

import hashlib
import http.server
import json
import os
import shutil
import stat
import subprocess
import sys
import tarfile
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


def _start_recording_http_server(body=b"unexpected network payload\n"):
    requests_seen = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            requests_seen.append(self.path)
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


def _same_path(a, b):
    return os.path.normcase(os.path.normpath(str(a))) == os.path.normcase(os.path.normpath(str(b)))


def _python_with_decoy(env, tmp):
    """Puts a decoy interpreter first on env's PATH and returns (the interpreter mud should
    choose, the decoy), or None when this machine has none mud could choose.

    On Linux and macOS mud takes python3 from the build environment's PATH, never the user's.
    On Windows it takes the user's PATH, without its WindowsApps folders, where python.exe may be
    the Microsoft Store's stub: the decoy is such a file, before this test's own interpreter."""
    if sys.platform == "win32":
        decoy_dir = tmp / "Microsoft" / "WindowsApps"
        decoy_dir.mkdir(parents=True)
        decoy = decoy_dir / "python.exe"
        decoy.write_bytes(b"")
        here = Path(sys.executable).parent
        chosen = next((here / name for name in ("python.exe", "python3.exe") if (here / name).is_file()), None)
        if chosen is None:
            return None
        env["PATH"] = os.pathsep.join([str(decoy_dir), str(here), env.get("PATH", "")])
        return chosen, decoy
    chosen = _system_python3()
    if not chosen:
        return None
    decoy_dir = tmp / "fake-bin"
    decoy_dir.mkdir()
    decoy = decoy_dir / "python3"
    decoy.write_text("#!/bin/sh\necho 'Python 3.99.0'\n", encoding="utf-8")
    decoy.chmod(decoy.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    env["PATH"] = f"{decoy_dir}{os.pathsep}{env.get('PATH', '')}"
    return chosen, decoy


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

        # mud's own pkg-config answers every dependency's build but on Windows (interception.md).
        expected_pc_flag = "0" if sys.platform == "win32" else "1"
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
        env = self.env()
        pythons = _python_with_decoy(env, self.tmp)
        if not pythons:
            self.skipTest("no interpreter mud could choose on this machine")
        chosen, decoy = pythons

        url, rev = self.lib_repo("ix-tool-python")
        self.registry({})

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

        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)
        py_exe = run.out.strip()
        self.assertTrue(py_exe, msg=repr(run))
        self.assertFalse(_same_path(py_exe, decoy), msg=f"the decoy was chosen: {py_exe!r}")
        self.assertTrue(_same_path(py_exe, chosen), msg=f"expected {chosen}, got {py_exe!r}")

    def test_only_a_library_that_uses_python_is_built_again_for_another(self):
        """store.md, "Libraries of the machine". Every library is given the interpreter's path."""
        if sys.platform != "win32" and not _system_python3():
            self.skipTest("no interpreter mud could choose on this machine")
        uses, uses_rev = self.lib_repo("ix-tool-python")
        plain, plain_rev = self.lib_repo("alpha", tag="v1")
        self.registry({"alpha": {"version": "1.0.0", "git": plain, "rev": plain_rev},
                       "ix-tool-python": {"version": "1.0.0", "git": uses, "rev": uses_rev}})
        env = self.env()
        path = env.get("PATH", "")
        if sys.platform == "win32":  # elsewhere the system's is chosen, whatever PATH holds
            for name in ("one", "two"):
                subprocess.run([sys.executable, "-m", "venv", "--without-pip", str(self.tmp / name)], check=True)
            env["PATH"] = f"{self.tmp / 'one' / 'Scripts'}{os.pathsep}{path}"
        proj = self.make_project("both", {
            "mud.toml": '[package]\nname = "both"\nversion = "0.1.0"\n\n[dependencies]\n'
                        'alpha = "1.0.0"\nix-tool-python = "1.0.0"\n',
            "src/main.cpp": '#include "ix_tool_python.hpp"\nint main() { return ix_tool_python_exe()[0] == 0; }\n'})
        self.assertOk(self.mud("build", cwd=proj, env=env))
        for name, uses_it in (("alpha", False), ("ix-tool-python", True)):
            for record in (self.home / "resolved").glob(name + "-*.json"):
                machine = json.loads(record.read_text(encoding="utf-8"))[0]["machine"]
                self.assertEqual("python" in machine, uses_it, msg=f"{name}: {machine}")
            self.assertEqual(len(self.entries(name)), 1)
        self.assertNotIn("Building", self.mud("build", cwd=proj, env=env).err)
        if sys.platform != "win32":
            return
        env["PATH"] = f"{self.tmp / 'two' / 'Scripts'}{os.pathsep}{path}"
        self.assertOk(self.mud("build", cwd=proj, env=env))
        self.assertEqual(len(self.entries("alpha")), 1)
        self.assertEqual(len(self.entries("ix-tool-python")), 2)

    def test_python_generates_a_source_file_while_a_wrapped_project_builds(self):
        env = self.env()
        pythons = _python_with_decoy(env, self.tmp)
        if not pythons:
            self.skipTest("no interpreter mud could choose on this machine")
        chosen, decoy = pythons
        proj = self.project("wrapped/python-gen")

        self.isolate(proj)
        run = self.mud("run", cwd=proj, env=env)
        self.assertOk(run)
        major, _, ran = run.out.strip().partition(" ")
        self.assertEqual(major, "3", msg=repr(run))
        # What each of FindPython3, FindPython and FindPythonInterp settled on.
        found = (proj / ".mud" / "build" / "dev" / "pythons.txt").read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(found), 3, msg=repr(found))
        for path in found:
            self.assertTrue(_same_path(path, chosen), msg=f"expected {chosen}, got {found!r}")
        # The interpreter that ran the script. macOS's /usr/bin/python3 starts the one of the
        # command line tools, which reports its own path.
        self.assertFalse(_same_path(ran, decoy), msg=repr(run))
        if sys.platform != "darwin":
            self.assertTrue(_same_path(ran, chosen), msg=f"expected {chosen}, ran {ran!r}")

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

    def test_fetchcontent_populate_during_configure_is_given_a_pinned_source(self):
        # The configure itself downloads nothing: mud fetches and pins the declared archive, and
        # the next pass gets it as FETCHCONTENT_SOURCE_DIR_<NAME> (interception.md, "Downloads
        # during a configure").
        url, rev = self.lib_repo("ix-dl-fc-populate")
        self.registry({})
        staged = self.tmp / "pop-payload" / "payload"
        staged.mkdir(parents=True)
        (staged / "CMakeLists.txt").write_text(
            "add_library(ix_populated_payload INTERFACE)\n", encoding="utf-8"
        )
        archive = self.tmp / "pop-payload" / "payload.tar.gz"
        with tarfile.open(archive, "w:gz") as tar:
            tar.add(staged, arcname="payload")
        body = archive.read_bytes()
        server, requests_seen = _start_recording_http_server(body)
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
            env = self.env()
            env["NO_PROXY"] = env["no_proxy"] = "127.0.0.1"
            built = self.mud("build", cwd=proj, env=env)
            self.assertOk(built)
            self.assertIn("`ix-dl-fc-populate` populates at CMakeLists.txt:20", built.err)
            # Asked for by mud alone: the configure runs offline.
            self.assertTrue(requests_seen, msg=repr(built))
            self.assertEqual(set(requests_seen), {"/archive.tar.gz"})
            self.assertEqual(len(_entry_metas(self.entries("ix-dl-fc-populate"))), 1)
            lock = (proj / "mud.lock").read_text(encoding="utf-8")
            self.assertIn('name = "ix-dl-fc-populate-ix_unintercepted_pop"', lock)
            self.assertIn('populate = "ix_unintercepted_pop"', lock)
            self.assertIn(hashlib.sha256(body).hexdigest(), lock)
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
