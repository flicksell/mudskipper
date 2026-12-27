"""What the next command does after one was stopped half-way, after files mud keeps were damaged,
and after a download broke off (docs/contracts/store.md, "After an interruption")."""

import os
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import unittest

import mudtest
from mudtest import AS_ROOT, IN_CI, MudTestCase, write_index


def manifest(rest=""):
    return f'[package]\nname = "app"\nversion = "0.1.0"\ncpp = 20\n{rest}'


LEAF_MAIN = (
    '#include <cstdio>\n#include "basic_leaf.hpp"\n'
    'int main() { std::printf("leaf=%d\\n", basic_leaf_value()); return 0; }\n'
)

# Windows has one way to stop a process from outside, which gives it no time for anything.
STOPS = [signal.SIGTERM] if sys.platform == "win32" else [signal.SIGTERM, signal.SIGKILL]


class InterruptedTest(MudTestCase):
    def start(self, *args, cwd, env=None):
        return subprocess.Popen(
            [str(mudtest.MUD_BINARY), *args],
            cwd=str(cwd),
            env=env or self.env(),
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            encoding="utf-8",
            errors="replace",
        )

    def leaf_project(self, name="app", source=None):
        if source is None:
            url, _ = self.lib_repo("basic-leaf")
            source = f'{{ git = "{url}", tag = "v1" }}'
        return self.make_project(
            name,
            {
                "mud.toml": manifest(f"\n[dependencies]\nbasic-leaf = {source}\n"),
                "src/main.cpp": LEAF_MAIN,
            },
        )

    def assertRuns(self, project, out="leaf=42\n", env=None):
        ran = self.mud("run", cwd=project, env=env)
        self.assertOk(ran)
        self.assertEqual(ran.out, out, msg=repr(ran))
        return ran

    def writable(self, folder):
        for root, dirs, files in os.walk(folder):
            for name in ["", *files]:
                os.chmod(os.path.join(root, name), 0o755)

    # ------------------------------------------------------------------ a mud that was killed

    def test_a_step_of_a_killed_build_does_not_write_into_the_next_one(self):
        for stop in STOPS:
            with self.subTest(stop=stop):
                name = f"steps{int(stop)}"
                proj = self.make_project(
                    name,
                    {
                        "CMakeLists.txt": "cmake_minimum_required(VERSION 3.20)\n"
                        f"project({name} CXX)\n"
                        "add_custom_command(OUTPUT gen.h DEPENDS step.cmake\n"
                        "  COMMAND ${CMAKE_COMMAND} -P ${CMAKE_SOURCE_DIR}/step.cmake)\n"
                        f"add_executable({name} main.cpp ${{CMAKE_BINARY_DIR}}/gen.h)\n"
                        f"target_include_directories({name} PRIVATE ${{CMAKE_BINARY_DIR}})\n",
                        "step.cmake": "file(TOUCH ${CMAKE_CURRENT_LIST_DIR}/started)\n"
                        "execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 4)\n"
                        'file(WRITE gen.h "#define VALUE 1\\n")\n',
                        "main.cpp": '#include <cstdio>\n#include "gen.h"\n'
                        'int main() { std::printf("%d\\n", VALUE); }\n',
                    },
                )
                building = self.start("build", cwd=proj)
                until = time.monotonic() + 120
                while not (proj / "started").exists():
                    self.assertLess(time.monotonic(), until, "the step did not start")
                    time.sleep(0.05)
                slept = time.monotonic() + 5
                building.send_signal(stop)
                building.communicate()
                self.assertNotEqual(building.returncode, 0)

                (proj / "step.cmake").write_text('file(WRITE gen.h "#define VALUE 2\\n")\n')
                self.assertRuns(proj, "2\n")
                time.sleep(max(0.0, slept - time.monotonic()))
                (generated,) = (proj / ".mud" / "build").rglob("gen.h")
                self.assertEqual(generated.read_text(), "#define VALUE 2\n")
                self.assertRuns(proj, "2\n")

    def test_a_first_build_that_was_killed_goes_on_from_there(self):
        url, _ = self.lib_repo("basic-leaf")
        for step in ("Fetching", "Resolving", "Building", "Configuring"):
            with self.subTest(step=step):
                self.home = self.tmp / f"home-{step}"
                self.home.mkdir()
                proj = self.leaf_project(f"app-{step}", f'{{ git = "{url}", tag = "v1" }}')
                building = self.start("build", cwd=proj)
                for line in building.stderr:
                    if line.lstrip().startswith(step):
                        break
                building.kill()
                building.communicate()
                self.assertRuns(proj)
                left = [path.name for folder in (self.home / "src", self.home / "store", proj)
                        for path in folder.iterdir() if ".tmp" in path.name]
                self.assertEqual(left, [])

    # ------------------------------------------------------------------ damaged afterwards

    def test_a_damaged_store_entry_is_built_again(self):
        proj = self.leaf_project()
        self.assertRuns(proj)

        def empty_metadata(entry):
            (entry / ".mud-meta.json").write_text("")

        def lose_library(entry):
            (library,) = [path for path in entry.rglob("*basic-leaf.*") if path.suffix in (".a", ".lib")]
            library.unlink()

        def empty_header(entry):
            next(entry.rglob("basic_leaf.hpp")).write_text("")

        for damage in (empty_metadata, lose_library, empty_header):
            for new_project in (False, True):
                with self.subTest(damage=damage.__name__, new_project=new_project):
                    damage(self.entries("basic-leaf")[0].path)
                    if new_project:
                        self.assertOk(self.mud("clean", cwd=proj))
                    # So that something is built, which is when it shows.
                    with open(proj / "src" / "main.cpp", "a", encoding="utf-8") as main:
                        main.write("// changed\n")
                    ran = self.assertRuns(proj)
                    self.assertIn("the store's build of `basic-leaf` is damaged and is built again",
                                  ran.err, msg=repr(ran))

    def test_a_damaged_source_is_fetched_again(self):
        proj = self.leaf_project()
        self.assertRuns(proj)
        shutil.rmtree(self.entries("basic-leaf")[0].path)
        (source,) = [path for path in (self.home / "src").iterdir() if path.is_dir()]
        self.writable(source / "src")
        shutil.rmtree(source / "src")
        os.chmod(source, 0o555)
        ran = self.assertRuns(proj)
        self.assertIn("the source of `basic-leaf` is damaged and is fetched again", ran.err)

    def test_what_mud_writes_into_its_home_is_not_used_when_it_was_cut_short(self):
        proj = self.leaf_project()
        self.assertRuns(proj)
        for folder in ("hook", "toolchain", "resolved", "projects"):
            for path in (self.home / folder).iterdir():
                path.write_text("")
        shutil.rmtree(self.entries("basic-leaf")[0].path)
        self.assertRuns(proj)
        for path in (self.home / "hook").glob("*.cmake"):
            self.assertGreater(path.stat().st_size, 0)

    def test_a_damaged_copy_of_the_index_is_fetched_again(self):
        repo = self.tmp / "index-repo"
        entries = {}
        for lib in ("basic-leaf", "basic-opts"):
            url, commit = self.lib_repo(lib)
            entries[lib] = {"version": "1.0.0", "git": url, "tag": "v1", "rev": commit,
                            "description": "A library"}
        write_index(repo, entries)
        self._git(repo, "init", "--quiet")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", "index")
        env = self.env()
        env["MUD_INDEX"] = repo.as_uri()
        proj = self.make_project("app", {"mud.toml": manifest(), "src/main.cpp": LEAF_MAIN})
        self.assertOk(self.mud("add", "basic-leaf", cwd=proj, env=env))
        (copies,) = (self.home / "index").iterdir()
        copy = copies / (copies / "current").read_text().strip()
        self.writable(copy)
        shutil.rmtree(copy / "libraries" / "basic-opts")
        (copy / "libraries" / "basic-leaf" / "library.toml").write_text("")
        added = self.mud("add", "basic-opts", cwd=proj, env=env)
        self.assertOk(added)
        self.assertRuns(proj, env=env)

    def test_a_clock_that_was_set_back_does_not_hide_an_edit(self):
        proj = self.leaf_project()
        self.assertRuns(proj)
        build = proj / ".mud" / "build" / "dev"
        # As an hour ahead would have left it: the times of the files, and those Ninja recorded.
        ahead = 3600
        log = build / ".ninja_log"
        lines = []
        for line in log.read_text().splitlines():
            fields = line.split("\t")
            if len(fields) == 5:
                unit = 10**9 if sys.platform != "win32" else 10**7
                fields[2] = str(int(fields[2]) + ahead * unit)
            lines.append("\t".join(fields))
        log.write_text("\n".join(lines) + "\n")
        deps = bytearray((build / ".ninja_deps").read_bytes())
        at = deps.index(b"\n") + 5
        while at + 4 <= len(deps):
            (size,) = struct.unpack_from("<I", deps, at)
            if size & 0x80000000:
                (when,) = struct.unpack_from("<Q", deps, at + 8)
                unit = 10**9 if sys.platform != "win32" else 10**7
                struct.pack_into("<Q", deps, at + 8, when + ahead * unit)
            at += 4 + (size & 0x7FFFFFFF)
        (build / ".ninja_deps").write_bytes(deps)
        for root, dirs, files in os.walk(build):
            for name in dirs + files:
                path = os.path.join(root, name)
                status = os.stat(path)
                os.utime(path, ns=(status.st_atime_ns, status.st_mtime_ns + ahead * 10**9))

        (proj / "src" / "main.cpp").write_text(LEAF_MAIN.replace("leaf=", "edited="))
        ran = self.assertRuns(proj, "edited=42\n")
        self.assertIn("the clock was set back", ran.err)
        self.assertNotIn("the clock was set back", self.assertRuns(proj, "edited=42\n").err)

    # ------------------------------------------------------------------ messages

    def test_a_lockfile_with_a_merge_conflict_says_how_to_keep_the_pins(self):
        proj = self.leaf_project()
        self.assertRuns(proj)
        lock = proj / "mud.lock"
        text = lock.read_text()
        lock.write_text(f"<<<<<<< HEAD\n{text}=======\n{text}>>>>>>> other\n")
        for command in ("build", "update", "status"):
            result = self.mud(command, cwd=proj)
            self.assertExit(result, 2)
            error, hint = self.assertErrorFormat(result, require_help=True)
            self.assertIn("mud.lock:1: git left a merge conflict here", error)
            self.assertIn("git checkout --ours mud.lock", hint)

    @unittest.skipIf(AS_ROOT or sys.platform == "win32", "no permission stops root, or a folder there")
    def test_a_home_that_cannot_be_written_is_named_with_what_to_do(self):
        proj = self.leaf_project()
        os.chmod(self.home, 0o555)
        try:
            result = self.mud("build", cwd=proj)
        finally:
            os.chmod(self.home, 0o755)
        self.assertExit(result, 1)
        _, hint = self.assertErrorFormat(result, require_help=True)
        self.assertIn("MUD_HOME", hint)
        self.assertRuns(proj)

    # ------------------------------------------------------------------ the network

    def serve(self, data):
        """An HTTP server on this machine that sends `self.send(data)` of what it says it sends,
        and then closes the connection, or keeps it open when `self.stall` is set."""
        server = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(server.close)
        self.open = []

        def answer():
            while True:
                try:
                    client, _ = server.accept()
                except OSError:
                    return
                self.open.append(client)
                client.recv(65536)
                client.sendall(b"HTTP/1.1 200 OK\r\nConnection: close\r\n"
                               b"Content-Length: %d\r\n\r\n" % len(data) + self.send(data))
                if not self.stall:
                    client.shutdown(socket.SHUT_RDWR)
                    client.close()

        threading.Thread(target=answer, daemon=True).start()
        return f"http://127.0.0.1:{server.getsockname()[1]}/leaf.tar.gz"

    def broken_download(self, stall):
        url, sha256 = self.lib_archive("basic-leaf")
        data = (self.tmp / "archives" / "basic-leaf.tar.gz").read_bytes()
        self.send, self.stall = (lambda data: data[: len(data) // 2]), stall
        proj = self.leaf_project(source=f'{{ url = "{self.serve(data)}", sha256 = "{sha256}" }}')
        result = self.mud("build", cwd=proj)
        self.assertExit(result, 1)
        _, hint = self.assertErrorFormat(result, require_help=True)
        self.assertIn("check the network connection and try again", hint)
        self.assertEqual(list((self.home / "src").iterdir()), [])
        self.send, self.stall = (lambda data: data), False
        self.assertRuns(proj)

    def test_a_download_that_breaks_off_is_made_again(self):
        self.broken_download(stall=False)

    @unittest.skipUnless(IN_CI, "takes the minute that a silent server is given")
    def test_a_server_that_goes_silent_is_given_up_on(self):
        self.broken_download(stall=True)
