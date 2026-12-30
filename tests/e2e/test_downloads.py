"""Downloads a configure makes itself: docs/contracts/interception.md, "Downloads during a
configure". The configure runs offline; a download that gives its hash is fetched by mud, once,
from a local server, and any other is named in the error."""

import hashlib
import base64
import http.server
import os
import tarfile
import threading
import unittest

from mudtest import MudTestCase

HELPER = b"set(HELPER_VALUE 7)\nset(IX_HELPER_VALUE 7)\n"
HELPER_SHA256 = hashlib.sha256(HELPER).hexdigest()


def _serve(files):
    """An HTTP server on 127.0.0.1 that serves `files` ({path: bytes}) and records each path
    asked for. Returns the server and the list of paths."""
    asked = []

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            asked.append(self.path)
            body = files.get(self.path)
            if body is None:
                self.send_response(404)
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, asked


def _manifest(name, rest):
    return f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n{rest}'


class Downloads(MudTestCase):
    def setUp(self):
        super().setUp()
        self.server, self.asked = _serve({"/helper.cmake": HELPER})
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.url = f"http://127.0.0.1:{self.server.server_address[1]}/helper.cmake"

    def env(self):
        env = super().env()
        # mud's own fetch reaches the local server whatever proxy the machine has.
        env["NO_PROXY"] = env["no_proxy"] = "127.0.0.1"
        return env

    def cached(self):
        return self.home / "downloads" / f"sha256-{HELPER_SHA256}"

    @unittest.skipIf(os.name == "nt", "HOME is not where curl looks on Windows")
    def test_a_private_archive_is_fetched_with_the_login_of_netrc(self):
        archive = self.tmp / "lib.tar.gz"
        source = self.make_project("private-lib", {"CMakeLists.txt": "project(private-lib C)\n"})
        with tarfile.open(archive, "w:gz") as packed:
            packed.add(source, "private-lib")
        login = "Basic " + base64.b64encode(b"ada:secret").decode()

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                known = self.headers.get("Authorization") == login
                body = archive.read_bytes() if known else b""
                self.send_response(200 if known else 401)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def log_message(self, *args):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f"http://127.0.0.1:{server.server_port}/lib.tar.gz"
        proj = self.make_project("app", {"mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n'})
        env = {**self.env(), "HOME": str(self.tmp)}
        refused = self.mud("add", "private-lib", "--url", url, cwd=proj, env=env)
        self.assertEqual(refused.code, 1, msg=repr(refused))
        self.assertIn("~/.netrc", refused.err)
        (self.tmp / ".netrc").write_text("machine 127.0.0.1 login ada password secret\n", encoding="utf-8")
        self.assertOk(self.mud("add", "private-lib", "--url", url, cwd=proj, env=env))

    @unittest.skipIf(os.name == "nt", "a shell script stands in for ssh")
    def test_what_ssh_says_is_in_the_error(self):
        ssh = self.tmp / "ssh.sh"
        ssh.write_text("#!/bin/sh\nprintf 'Host key verification failed.\\r\\n' >&2\nexit 255\n", encoding="utf-8")
        ssh.chmod(0o755)
        proj = self.make_project("app", {"mud.toml": '[package]\nname = "app"\nversion = "0.1.0"\n'})
        env = {**self.env(), "GIT_SSH_COMMAND": str(ssh)}
        failed = self.mud("add", "lib", "--git", "git@example.com:ada/lib.git", cwd=proj, env=env)
        self.assertEqual(failed.code, 1, msg=repr(failed))
        self.assertIn("Could not read from remote repository: Host key verification failed", failed.err)

    def test_a_download_without_a_hash_is_named_with_what_to_do(self):
        # Ogre downloads pugixml with no hash in its configure.
        proj = self.project("wrapped/download")
        self.isolate(proj)
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("configuring `download` failed, and mud stopped a download it made", message)
        self.assertIn("http://127.0.0.1:9/pugixml-1.15.tar.gz, at CMakeLists.txt:5", message)
        self.assertIn("EXPECTED_HASH", help_line, msg=repr(failed))
        self.assertIn("[cmake] options", help_line, msg=repr(failed))
        # The project's own message is still shown.
        self.assertIn("Downloading pugixml failed", failed.err, msg=repr(failed))
        self.assertFalse((self.home / "downloads").exists())

    def probe_index(self):
        url, rev = self.lib_repo("basic-find", tag="v1", branch="main")
        self.registry({"basic-find": {"version": "1.0.0", "git": url, "tag": "v1", "rev": rev,
                                      "find": ["custompkg"]}})

    def test_a_download_the_failure_does_not_follow_from_is_not_blamed(self):
        # arrayfire downloads a file only to see whether it is online, and goes on without it;
        # what stops it is a library mud answered "not found" (held-out-projects.md, N6).
        self.probe_index()
        proj = self.make_project("probe", {"CMakeLists.txt": (
            "cmake_minimum_required(VERSION 3.20)\nproject(probe C)\n"
            "file(DOWNLOAD http://127.0.0.1:9/README ${CMAKE_BINARY_DIR}/probe STATUS status)\n"
            "find_package(custompkg)\n"
            "if(NOT custompkg_FOUND)\n  message(FATAL_ERROR \"custompkg is required\")\nendif()\n")})
        self.isolate(proj)
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, help_line = self.assertErrorFormat(failed, require_help=True)
        self.assertTrue(message.endswith("configuring `probe` failed"), msg=repr(failed))
        self.assertIn("     Missing `custompkg` (find_package, optional): mud add basic-find",
                      failed.err, msg=repr(failed))
        self.assertIn("mud add basic-find", help_line)

    def test_a_stopped_download_that_is_the_error_keeps_the_missing_lines(self):
        self.probe_index()
        proj = self.make_project("both", {"CMakeLists.txt": (
            "cmake_minimum_required(VERSION 3.20)\nproject(both C)\n"
            "find_package(custompkg)\n"
            "file(DOWNLOAD http://127.0.0.1:9/data.tar.gz ${CMAKE_BINARY_DIR}/data STATUS status)\n"
            "list(GET status 0 code)\n"
            "if(NOT code EQUAL 0)\n  message(FATAL_ERROR \"Downloading data failed\")\nendif()\n")})
        self.isolate(proj)
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, _ = self.assertErrorFormat(failed, require_help=True)
        self.assertIn("mud stopped a download it made: http://127.0.0.1:9/data.tar.gz, at "
                      "CMakeLists.txt:4", message)
        self.assertIn("     Missing `custompkg` (find_package, optional): mud add basic-find",
                      failed.err, msg=repr(failed))

    def test_a_download_with_a_hash_is_fetched_once_and_given_to_the_configure(self):
        # Projects fetch CPM.cmake this way, with CPM's get_cpm.cmake.
        proj = self.project("wrapped/download-hashed")
        (proj / "mud.toml").write_text(
            _manifest(
                "download-hashed",
                '[cmake]\nroot = "CMakeLists.txt"\n'
                f'options = {{ HELPER_URL = "{self.url}", HELPER_SHA256 = "{HELPER_SHA256}" }}\n',
            ),
            encoding="utf-8",
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "helper=7\n", msg=repr(ran))
        self.assertIn(f"Downloading {self.url}", ran.err, msg=repr(ran))
        self.assertEqual(self.asked, ["/helper.cmake"])
        self.assertEqual(self.cached().read_bytes(), HELPER)

        # From the per-user folder from then on: a clean build asks the server nothing.
        self.assertOk(self.mud("clean", cwd=proj))
        again = self.mud("run", cwd=proj)
        self.assertOk(again)
        self.assertEqual(again.out, "helper=7\n", msg=repr(again))
        self.assertNotIn("Downloading", again.err, msg=repr(again))
        self.assertEqual(self.asked, ["/helper.cmake"])

        # What is kept is checked each time it is given, and fetched again when it is not what the
        # hash says.
        self.cached().write_bytes(HELPER.replace(b"7", b"8"))
        self.assertOk(self.mud("clean", cwd=proj))
        repaired = self.mud("run", cwd=proj)
        self.assertOk(repaired)
        self.assertEqual(repaired.out, "helper=7\n", msg=repr(repaired))
        self.assertEqual(self.asked, ["/helper.cmake"] * 2)
        self.assertEqual(self.cached().read_bytes(), HELPER)

    def test_a_download_whose_content_is_not_the_hash_is_an_error(self):
        proj = self.project("wrapped/download-hashed")
        wrong = "0" * 64
        (proj / "mud.toml").write_text(
            _manifest(
                "download-hashed",
                '[cmake]\nroot = "CMakeLists.txt"\n'
                f'options = {{ HELPER_URL = "{self.url}", HELPER_SHA256 = "{wrong}" }}\n',
            ),
            encoding="utf-8",
        )
        failed = self.mud("build", cwd=proj)
        self.assertExit(failed, 1)
        message, _ = self.assertErrorFormat(failed)
        self.assertIn("cmake/get_helper.cmake:2", message, msg=repr(failed))
        self.assertIn("does not have the SHA256", message, msg=repr(failed))
        self.assertFalse((self.home / "downloads" / f"sha256-{wrong}").exists())

    def test_a_dependency_that_downloads_with_a_hash_is_built(self):
        # tracy declares PPQSort, whose configure downloads CPM.cmake with its hash.
        url, rev = self.lib_repo("ix-dl-hashed")
        self.registry({})
        proj = self.make_project(
            "dl-hashed-dep",
            {
                "mud.toml": _manifest(
                    "dl-hashed-dep",
                    "[dependencies]\n"
                    f'ix-dl-hashed = {{ git = "{url}", rev = "{rev}", options = '
                    f'{{ IX_HELPER_URL = "{self.url}", IX_HELPER_SHA256 = "{HELPER_SHA256}" }} }}\n',
                ),
                "src/main.cpp": (
                    "#include <cstdio>\n"
                    '#include "ix_dl_hashed.hpp"\n'
                    'int main() { std::printf("value=%d\\n", ix_dl_hashed_value()); }\n'
                ),
            },
        )
        ran = self.mud("run", cwd=proj)
        self.assertOk(ran)
        self.assertEqual(ran.out, "value=7\n", msg=repr(ran))
        self.assertIn(f"Downloading {self.url}", ran.err, msg=repr(ran))
        self.assertEqual(self.asked, ["/helper.cmake"])
        self.assertEqual(len(self.entries("ix-dl-hashed")), 1)


if __name__ == "__main__":
    unittest.main()
