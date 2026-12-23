"""Wrapped mode first-run UX: init, add without manifest, missing find_package and
FetchContent diagnostics, and root discovery."""

import http.server
import json
import shutil
import threading

from mudtest import MudTestCase


def _start_recording_http_server():
    requests_seen = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            requests_seen.append(self.path)
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.end_headers()
            self.wfile.write(b"ok")

        def log_message(self, format, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server, requests_seen


class WrappedUxTest(MudTestCase):
    def test_init_in_cmake_folder_writes_wrapped_manifest_and_builds(self):
        proj = self.project("wrapped/plain-exe")
        before = self.project_entries(proj)

        res = self.mud("init", cwd=proj)
        self.assertOk(res)
        self.assertStatusLine(res, "Creating")
        self.assertIn("mud.toml", res.err, msg=repr(res))

        # Only mud.toml, .gitignore and AGENTS.md are added; no starter source files.
        self.assertEqual(
            self.project_entries(proj) - before, {"mud.toml", ".gitignore", "AGENTS.md"}
        )
        self.assertIn("mud help existing-cmake", (proj / "AGENTS.md").read_text(encoding="utf-8"))
        manifest = (proj / "mud.toml").read_text(encoding="utf-8")
        # Name comes from project(plain LANGUAGES CXX) in CMakeLists.txt, not the folder plain-exe.
        self.assertIn('name = "plain"', manifest)
        self.assertIn('root = "CMakeLists.txt"', manifest)
        # No `cpp`: the project keeps its own C++ standard.
        self.assertNotIn("cpp", manifest)
        self.assertFalse((proj / "src").exists())

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "Hello from plain\n", msg=repr(ran))

        # --name overrides the project() name.
        by_flag = self.make_project(
            "init-flag",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(from_cmake CXX)\n",
                ".gitignore": "# keep\n",
            },
        )
        self.assertOk(self.mud("init", "--name", "chosen-name", cwd=by_flag))
        self.assertIn('name = "chosen-name"', (by_flag / "mud.toml").read_text(encoding="utf-8"))
        self.assertEqual((by_flag / ".gitignore").read_text(encoding="utf-8"), "# keep\n")

        # Invalid project() name falls back to the folder name.
        fallback = self.make_project(
            "valid-folder",
            {
                "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\nproject(NotValidName CXX)\n",
            },
        )
        self.assertOk(self.mud("init", cwd=fallback))
        self.assertIn('name = "valid-folder"', (fallback / "mud.toml").read_text(encoding="utf-8"))

    def test_add_in_cmake_folder_without_manifest_creates_manifest_and_builds(self):
        url, rev = self.lib_repo("alpha", tag="v1")
        self.registry(
            {
                "alpha": {
                    "version": "1.0.0",
                    "git": url,
                    "tag": "v1",
                    "rev": rev,
                }
            }
        )
        proj = self.project("wrapped/find-package")
        self.assertFalse((proj / "mud.toml").exists())

        # A failed add leaves no mud.toml or mud.lock behind.
        bad = self.mud("add", "no-such-pkg", cwd=proj)
        self.assertExit(bad, 2)
        self.assertErrorFormat(bad, require_help=True)
        self.assertFalse((proj / "mud.toml").exists())
        self.assertFalse((proj / "mud.lock").exists())

        res = self.mud("add", "alpha", cwd=proj)
        self.assertOk(res)
        self.assertStatusLine(res, "Creating")
        self.assertIn("mud.toml", res.err, msg=repr(res))
        self.assertStatusLine(res, "Adding")
        self.assertIn("alpha 1.0.0 to dependencies", res.err, msg=repr(res))

        manifest = (proj / "mud.toml").read_text(encoding="utf-8")
        self.assertIn('name = "uses_alpha"', manifest)
        self.assertIn('root = "CMakeLists.txt"', manifest)
        self.assertIn('alpha = "1.0.0"', manifest)
        self.assertTrue((proj / "mud.lock").is_file())
        self.assertFalse((proj / "src").exists())

        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "alpha_value() = 11\n", msg=repr(ran))

    def test_add_names_the_manifest_when_project_and_folder_names_are_no_package_names(self):
        # devilutionX, llama.cpp: the `mud add` the build error suggests works as it is.
        url, rev = self.lib_repo("alpha", tag="v1")
        self.registry({"alpha": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev}})
        fixture = self.project("wrapped/find-package")
        proj = self.tmp / "Foo.Bar"
        shutil.copytree(fixture, proj)
        cmake = proj / "CMakeLists.txt"
        cmake.write_text(
            cmake.read_text(encoding="utf-8").replace("project(uses_alpha", 'project("Foo.Bar"'),
            encoding="utf-8",
        )

        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        self.assertIn("mud add alpha", failed.err, msg=repr(failed))

        res = self.mud("add", "alpha", cwd=proj)
        self.assertOk(res)
        self.assertIn(
            "Creating mud.toml for `foo-bar` (named after `Foo.Bar`)", res.err, msg=repr(res)
        )
        self.assertIn('name = "foo-bar"', (proj / "mud.toml").read_text(encoding="utf-8"))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "alpha_value() = 11\n", msg=repr(ran))

    def test_missing_find_package_error_suggests_index_or_git_add(self):
        url, rev = self.lib_repo("alpha", tag="v1")
        self.registry(
            {
                "alpha-pkg": {
                    "version": "1.0.0",
                    "git": url,
                    "tag": "v1",
                    "rev": rev,
                    "find": ["alpha"],
                }
            }
        )
        # Indexed package (different CMake find name -> index package name).
        proj = self.project("wrapped/find-package")
        # On this machine's terms: it lacks the library, and the index has it.
        lacking = self.mud("build", cwd=proj)
        self.assertExit(lacking, 1)
        message, help_line = self.assertErrorFormat(lacking, require_help=True)
        self.assertIn("`alpha`, which CMake does not find on this machine", message)
        self.assertIn("mud add alpha-pkg", help_line, msg=repr(lacking))
        self.isolate(proj)
        missing = self.mud("build", cwd=proj)
        self.assertExit(missing, 1)
        message, help_line = self.assertErrorFormat(missing, require_help=True)
        self.assertIn("`alpha`", message, msg=repr(missing))
        self.assertIn("`alpha-pkg`", message, msg=repr(missing))
        self.assertIn("mud add alpha-pkg", help_line, msg=repr(missing))
        # CMake's long find_package message is replaced, not dumped.
        self.assertNotIn("Could not find a package configuration file", missing.err, msg=repr(missing))

        # Running the suggested command makes the project build and run.
        self.assertOk(self.mud("add", "alpha-pkg", cwd=proj))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "alpha_value() = 11\n", msg=repr(ran))

        # Unmapped package suggests `mud add <name> --git <url>`.
        unmapped = self.make_project(
            "unmapped-find",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(unmapped_find CXX)\n"
                    "find_package(SomeCustomLib REQUIRED)\n"
                    "add_executable(unmapped_find main.cpp)\n"
                ),
                "main.cpp": "int main() { return 0; }\n",
            },
        )
        lacking = self.mud("build", cwd=unmapped)
        self.assertExit(lacking, 1)
        _, help_line = self.assertErrorFormat(lacking, require_help=True)
        self.assertIn("install it, as the project's instructions say", help_line)
        self.isolate(unmapped)
        res = self.mud("build", cwd=unmapped)
        self.assertExit(res, 1)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`SomeCustomLib`", message, msg=repr(res))
        self.assertIn("neither a dependency nor in the index", message, msg=repr(res))
        self.assertIn("mud add somecustomlib --git <url>", help_line, msg=repr(res))
        self.assertNotIn("Could not find a package configuration file", res.err, msg=repr(res))

    def test_fetchcontent_error_suggests_add_and_added_dep_answers_from_store(self):
        base_url, base_rev = self.lib_repo("ix-base", tag="v1")
        remote_url = "https://example.invalid/org/ix-base.git"
        self.registry(
            {
                "ix-base": {
                    "version": "1.2.0",
                    "git": base_url,
                    "tag": "v1",
                    "rev": base_rev,
                    "find": ["IxBase"],
                    "repositories": [remote_url],
                }
            }
        )
        proj = self.make_project(
            "wrapped-fc",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(fc_demo LANGUAGES CXX)\n"
                    "include(FetchContent)\n"
                    "FetchContent_Declare(\n"
                    "  my_base\n"
                    f"  GIT_REPOSITORY {remote_url}\n"
                    "  GIT_TAG v1.2.0\n"
                    ")\n"
                    "FetchContent_MakeAvailable(my_base)\n"
                    "add_executable(fc_demo main.cpp)\n"
                    "target_link_libraries(fc_demo PRIVATE IxBase::ix-base)\n"
                ),
                "main.cpp": (
                    "#include <cstdio>\n"
                    '#include "ix_base.hpp"\n'
                    'int main() { std::printf("fc=%d\\n", ix_base_value()); }\n'
                ),
            },
        )

        # Before adding: the declaration is a dependency of its own, ix-base by its URL, from the
        # source it names, which cannot be reached; the error says where it is declared.
        self.isolate(proj)
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("`ix-base`", message, msg=repr(failed))
        self.assertIn(remote_url, message, msg=repr(failed))
        self.assertIn("CMakeLists.txt:4", help_line, msg=repr(failed))
        self.assertIn("mud.toml", help_line, msg=repr(failed))

        # After adding: the hook answers FetchContent from the store without downloading.
        self.assertOk(self.mud("add", "ix-base", cwd=proj))
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "fc=101\n", msg=repr(ran))

        log = proj / ".mud" / "build" / "dev" / ".mud-hook" / "requests.jsonl"
        requests = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
        fc_records = [r for r in requests if r["kind"] == "FetchContent" and r["name"] == "my_base"]
        self.assertTrue(fc_records, msg=repr(requests))
        self.assertEqual(fc_records[-1]["answer"], "store", msg=repr(fc_records))

        # An unmapped URL is a dependency under the name the project gave it.
        unmapped = self.make_project(
            "wrapped-fc-unmapped",
            {
                "CMakeLists.txt": (
                    "cmake_minimum_required(VERSION 3.20)\n"
                    "project(fc_unmapped LANGUAGES CXX)\n"
                    "include(FetchContent)\n"
                    "FetchContent_Declare(\n"
                    "  otherlib\n"
                    "  GIT_REPOSITORY https://example.invalid/org/otherlib.git\n"
                    "  GIT_TAG v1\n"
                    ")\n"
                    "FetchContent_MakeAvailable(otherlib)\n"
                ),
            },
        )
        self.isolate(unmapped)
        res = self.mud("build", cwd=unmapped)
        self.assertExit(res, 1)
        message, help_line = self.assertErrorFormat(res, require_help=True)
        self.assertIn("`otherlib`", message, msg=repr(res))
        self.assertIn("https://example.invalid/org/otherlib.git", message, msg=repr(res))
        self.assertIn("CMakeLists.txt:4", help_line, msg=repr(res))

    def test_root_discovery_from_subfolders_and_no_project_message(self):
        # Native project: walks up from a nested folder with neither mud.toml nor CMakeLists.txt.
        native = self.project("exe-only")
        nested_native = native / "nested" / "deep"
        nested_native.mkdir(parents=True)
        self.assertOk(self.mud("build", cwd=nested_native))
        self.assertTrue((native / ".mud" / "build" / "dev" / "build.ninja").is_file())

        # Wrapped project without a manifest: per contract, only the starting folder counts.
        wrapped = self.project("wrapped/lib-exe-tests")
        from_sub = self.mud("build", cwd=wrapped / "lib" / "src")
        self.assertExit(from_sub, 2)
        _, help_line = self.assertErrorFormat(from_sub, require_help=True)
        self.assertIn("no mud.toml found", from_sub.err, msg=repr(from_sub))
        self.assertIn("mud new", help_line, msg=repr(from_sub))
        self.assertIn("CMakeLists.txt", help_line, msg=repr(from_sub))

        # Wrapped project with a manifest: walks up from both a plain subfolder and a subdir
        # holding its own CMakeLists.txt.
        self.assertOk(self.mud("init", cwd=wrapped))
        self.assertOk(self.mud("build", cwd=wrapped / "lib" / "src"))
        self.assertTrue((wrapped / ".mud" / "build" / "dev" / "build.ninja").is_file())
        self.assertOk(self.mud("build", cwd=wrapped / "app"))

        # Folder with neither mud.toml nor CMakeLists.txt anywhere above it.
        empty = self.tmp / "empty-dir" / "sub"
        empty.mkdir(parents=True)
        none = self.mud("build", cwd=empty)
        self.assertExit(none, 2)
        _, help_line = self.assertErrorFormat(none, require_help=True)
        self.assertIn("no mud.toml found", none.err, msg=repr(none))
        self.assertIn("mud new", help_line, msg=repr(none))
        self.assertIn("CMakeLists.txt", help_line, msg=repr(none))

    def test_project_configure_is_offline_in_native_and_wrapped_mode(self):
        server, requests_seen = _start_recording_http_server()
        try:
            port = server.server_address[1]
            dl_url = f"http://127.0.0.1:{port}/payload.tar.gz"

            # Wrapped mode: FetchContent_Populate is stopped by FETCHCONTENT_FULLY_DISCONNECTED=ON,
            # and mud fetches the declared source itself, outside the configure (here a file that
            # is no archive, so the build fails); file(DOWNLOAD) is stopped by the offline proxy.
            # No configure's request reaches the server.
            pop_url = f"http://127.0.0.1:{port}/populate.tar.gz"
            wrapped_pop = self.make_project(
                "wrapped-populate",
                {
                    "CMakeLists.txt": (
                        "cmake_minimum_required(VERSION 3.20)\n"
                        "project(wrapped_pop LANGUAGES CXX)\n"
                        "include(FetchContent)\n"
                        "if(POLICY CMP0169)\n  cmake_policy(SET CMP0169 OLD)\nendif()\n"
                        f"FetchContent_Declare(some_dep URL {pop_url} DOWNLOAD_EXTRACT_TIMESTAMP TRUE)\n"
                        "FetchContent_Populate(some_dep)\n"
                        'add_subdirectory("${some_dep_SOURCE_DIR}" "${some_dep_BINARY_DIR}")\n'
                    ),
                },
            )
            self.isolate(wrapped_pop)
            pop = self.mud("build", cwd=wrapped_pop)
            self.assertExit(pop, 1)
            self.assertErrorFormat(pop)

            wrapped_dl = self.make_project(
                "wrapped-download",
                {
                    "CMakeLists.txt": (
                        "cmake_minimum_required(VERSION 3.20)\n"
                        "project(wrapped_dl LANGUAGES CXX)\n"
                        f'file(DOWNLOAD "{dl_url}" "${{CMAKE_BINARY_DIR}}/out" STATUS st TIMEOUT 5)\n'
                        "list(GET st 0 code)\n"
                        'if(NOT code EQUAL 0)\n  message(FATAL_ERROR "download blocked: ${st}")\nendif()\n'
                    ),
                },
            )
            self.isolate(wrapped_dl)
            dl = self.mud("build", cwd=wrapped_dl)
            self.assertExit(dl, 1)
            self.assertErrorFormat(dl)
            self.assertIn("download blocked", dl.err, msg=repr(dl))

            # Native mode: a build.cmake FetchContent declaration is fetched from the source it
            # names, here unreachable, and FetchContent_Populate / file(DOWNLOAD) are blocked
            # offline with zero requests.
            base_url, base_rev = self.lib_repo("ix-base", tag="v1")
            remote_url = "https://example.invalid/org/ix-base.git"
            self.registry(
                {
                    "ix-base": {
                        "version": "1.2.0",
                        "git": base_url,
                        "tag": "v1",
                        "rev": base_rev,
                        "find": ["IxBase"],
                        "repositories": [remote_url],
                    }
                }
            )
            native_fc = self.make_project(
                "native-fc",
                {
                    "mud.toml": '[package]\nname = "native-fc"\nversion = "0.1.0"\n',
                    "src/main.cpp": "int main() { return 0; }\n",
                    "build.cmake": (
                        "include(FetchContent)\n"
                        f"FetchContent_Declare(my_base GIT_REPOSITORY {remote_url} GIT_TAG v1.2.0)\n"
                        "FetchContent_MakeAvailable(my_base)\n"
                    ),
                },
            )
            fc_res = self.mud("build", cwd=native_fc)
            self.assertExit(fc_res, 1)
            message, help_line = self.assertErrorFormat(fc_res, require_help=True)
            self.assertIn("`ix-base`", message, msg=repr(fc_res))
            self.assertIn(remote_url, message, msg=repr(fc_res))
            self.assertIn("build.cmake:2", help_line, msg=repr(fc_res))

            native_dl = self.make_project(
                "native-download",
                {
                    "mud.toml": '[package]\nname = "native-dl"\nversion = "0.1.0"\n',
                    "src/main.cpp": "int main() { return 0; }\n",
                    "build.cmake": (
                        f'file(DOWNLOAD "{dl_url}" "${{CMAKE_BINARY_DIR}}/out" STATUS st TIMEOUT 5)\n'
                        "list(GET st 0 code)\n"
                        'if(NOT code EQUAL 0)\n  message(FATAL_ERROR "download blocked: ${st}")\nendif()\n'
                    ),
                },
            )
            native_dl_res = self.mud("build", cwd=native_dl)
            self.assertExit(native_dl_res, 1)
            self.assertErrorFormat(native_dl_res)
            self.assertIn("download blocked", native_dl_res.err, msg=repr(native_dl_res))
            configures = [path for path in requests_seen if path != "/populate.tar.gz"]
            self.assertEqual(configures, [], msg=f"unexpected HTTP requests: {requests_seen!r}")
        finally:
            server.shutdown()
            server.server_close()
