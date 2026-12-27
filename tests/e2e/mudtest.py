"""Shared helpers for end-to-end tests. See docs/contracts/testing.md."""

import functools
import gzip
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
FIXTURES = REPO / "tests" / "fixtures"

# Set by run.py before tests are loaded.
MUD_BINARY = None

# No permission stops root, and only root can give a file to somebody else.
AS_ROOT = hasattr(os, "geteuid") and os.geteuid() == 0
# The machines of the CI, which a test may change: they are thrown away.
IN_CI = os.environ.get("GITHUB_ACTIONS") == "true"
# Whether a test may do as root what the user may not: on the Linux machines of the CI alone.
CAN_SUDO = IN_CI and sys.platform == "linux"


def remove_tree(path):
    """shutil.rmtree for a folder that may hold what mud makes read-only: the store's sources
    (docs/contracts/store.md, "Sources")."""
    for root, dirs, files in os.walk(path):
        for name in dirs + files:
            full = os.path.join(root, name)
            if not os.path.islink(full):
                os.chmod(full, os.stat(full).st_mode | stat.S_IWUSR)
    os.chmod(path, os.stat(path).st_mode | stat.S_IWUSR)
    shutil.rmtree(path)


def folder_links():
    """How a link to a folder can be made on this system, as {kind: make(target, link)}. A
    junction is Windows' own, which no user needs a right to make and no is_symlink() names."""

    def symbolic(target, link):
        try:
            os.symlink(target, link, target_is_directory=True)
        except OSError as error:
            raise unittest.SkipTest(f"cannot make symbolic links here: {error}")

    kinds = {"symbolic link": symbolic}
    if sys.platform == "win32":
        import _winapi

        kinds["junction"] = lambda target, link: _winapi.CreateJunction(str(target), str(link))
    return kinds


def is_link(path):
    """Whether `path` is a symbolic link or a junction."""
    if os.path.islink(path):
        return True
    try:
        return bool(getattr(os.lstat(path), "st_reparse_tag", 0))
    except FileNotFoundError:
        return False


def contents(root):
    """What is under `root`, links not followed: {relative path: bytes, or None for a folder}."""
    return {
        path.relative_to(root).as_posix(): path.read_bytes() if path.is_file() else None
        for path in sorted(Path(root).rglob("*"))
    }


def own_by_another(*paths):
    """Gives files and folders to a user who is neither the one running the tests nor root.
    Skips the test where nobody may."""
    paths = [str(path) for path in paths]
    if sys.platform == "win32":
        if not IN_CI:
            raise unittest.SkipTest("needs an administrator, to give a file to another user")
        for path in paths:
            guests = "*S-1-5-32-546"
            subprocess.run(["icacls", path, "/setowner", guests], check=True, capture_output=True)
    elif AS_ROOT:
        for path in paths:
            os.chown(path, 12345, -1, follow_symlinks=False)
    elif CAN_SUDO:
        subprocess.run(["sudo", "-n", "chown", "-h", "12345", *paths], check=True)
    else:
        raise unittest.SkipTest("needs root, to give a file to another user")


def short_path(path):
    """The path in Windows' short names (`PROGRA~1`), or None when the disk keeps none."""
    import ctypes

    buffer = ctypes.create_unicode_buffer(1024)
    length = ctypes.windll.kernel32.GetShortPathNameW(str(path), buffer, len(buffer))
    short = buffer.value if 0 < length < len(buffer) else ""
    return Path(short) if "~" in Path(short).name else None


class Completed:
    def __init__(self, code, out, err):
        self.code = code
        self.out = out
        self.err = err

    def __repr__(self):
        return f"exit {self.code}\n--- stdout\n{self.out}\n--- stderr\n{self.err}"


class Entry:
    """One store entry: its folder and its parsed .mud-meta.json."""

    def __init__(self, path, meta):
        self.path = path
        self.meta = meta

    def __repr__(self):
        return f"Entry({self.path.name})"


def _toml_key(key):
    return key if re.fullmatch(r"[A-Za-z0-9_-]+", key) else json.dumps(key, ensure_ascii=False)


def _toml_value(value):
    """A string, boolean, integer, list or dictionary as TOML; a dictionary as an inline table."""
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, str):
        return json.dumps(value, ensure_ascii=False)
    if isinstance(value, (list, tuple)):
        return "[" + ", ".join(_toml_value(item) for item in value) + "]"
    if isinstance(value, dict):
        items = [f"{_toml_key(key)} = {_toml_value(item)}" for key, item in value.items()]
        return "{ " + ", ".join(items) + " }" if items else "{}"
    raise TypeError(f"no TOML form for {value!r}")


def network(test):
    """Marks a test that needs the network. Skipped unless MUD_TEST_NETWORK=1."""

    @functools.wraps(test)
    def wrapper(*args, **kwargs):
        if os.environ.get("MUD_TEST_NETWORK") != "1":
            raise unittest.SkipTest("needs the network; set MUD_TEST_NETWORK=1")
        return test(*args, **kwargs)

    return wrapper


@functools.lru_cache(maxsize=None)
def _has_command(command):
    result = subprocess.run(
        [str(MUD_BINARY), "help", command], capture_output=True, text=True, timeout=60
    )
    return result.returncode == 0


def needs_command(command):
    """Marks a test that also uses `mud <command>`. Skipped while the binary under test does
    not know that command, so that a test of another feature does not wait for it."""

    def decorate(test):
        @functools.wraps(test)
        def wrapper(*args, **kwargs):
            if not _has_command(command):
                raise unittest.SkipTest(f"this mud has no `{command}` command yet")
            return test(*args, **kwargs)

        return wrapper

    return decorate


# What is true of one version of a library: the keys of its source.toml.
OF_VERSION = ("version", "tag", "rev", "url", "sha256", "withdrawn")


def write_index(root, entries):
    """Writes `entries` ({name: keys, or a list of keys for several versions}) as the folders of an
    index below `root`: the source keys, and what a version has apart from the others, in its
    source.toml, the rest in library.toml. `patches` and `files` are {path: text}."""
    for name, versions in entries.items():
        versions = versions if isinstance(versions, list) else [versions]
        folder = root / "libraries" / name
        common = {key: value for key, value in {"name": name, **versions[0]}.items()
                  if key not in OF_VERSION + ("patches", "files")
                  and all(other.get(key, value if key == "name" else None) == value for other in versions)}
        write_toml(folder / "library.toml", common)
        for keys in versions:
            own = folder / "versions" / str(keys.get("version", "none"))
            write_toml(own / "source.toml", {key: value for key, value in keys.items()
                                             if key not in common and key not in ("patches", "files")})
            for kind in ("patches", "files"):
                for path, text in keys.get(kind, {}).items():
                    (own / kind / path).parent.mkdir(parents=True, exist_ok=True)
                    (own / kind / path).write_bytes(text.encode())


def write_toml(path, keys):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("".join(f"{_toml_key(key)} = {_toml_value(value)}\n" for key, value in keys.items()),
                    encoding="utf-8")


def read_entries(root):
    """The entries of an index folder, by name: each version's, oldest first."""
    sys.path.insert(0, str(REPO / "index" / "tools"))
    import library  # the index's own reader

    return {name: [version.entry for version in found.versions] for name, found in library.load_index(root).items()}


def entry_text(entry):
    """An entry in one piece, as mud writes it into mud.lock (lockfile.md, "Index entries")."""
    first = ("name", "version", "git", "url", "tag", "rev", "sha256")

    def is_table(value):
        return isinstance(value, dict) and value != {"unset": True}

    def value_text(value):
        if isinstance(value, dict):
            return "{ " + ", ".join(f"{key_text(k)} = {value_text(v)}" for k, v in sorted(value.items())) + " }"
        if isinstance(value, list):
            return "[" + ", ".join(map(value_text, value)) + "]"
        return json.dumps(value, ensure_ascii=False)

    def key_text(key):
        return key if re.fullmatch(r"[A-Za-z0-9_-]+", key) else json.dumps(key, ensure_ascii=False)

    def table_text(table, path):
        keys = [key for key in first if key in table] if not path else []
        keys += [key for key in sorted(table) if key not in keys]
        lines = [f"{key_text(key)} = {value_text(table[key])}\n" for key in keys if not is_table(table[key])]
        for key in keys:
            if is_table(table[key]):
                if not table[key] or not all(map(is_table, table[key].values())):
                    lines.append(f"\n[{path}{key_text(key)}]\n")
                lines.append(table_text(table[key], f"{path}{key_text(key)}."))
        return "".join(lines)

    return table_text(entry, "")


class MudTestCase(unittest.TestCase):
    """Each test gets its own temporary folder and its own MUD_HOME inside it."""

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="mudtest-")
        self.tmp = Path(self._tmp.name).resolve()
        self.home = self.tmp / "mud-home"
        self.home.mkdir()
        self._registry = None

    def tearDown(self):
        self._tmp.cleanup()

    def project(self, fixture):
        """Copies tests/fixtures/<fixture> into the temporary folder and returns the copy."""
        target = self.tmp / fixture
        shutil.copytree(FIXTURES / fixture, target)
        return target

    def env(self):
        env = dict(os.environ)
        env["MUD_HOME"] = str(self.home)
        env["NO_COLOR"] = "1"
        # The index is the built-in one unless the test wrote its own with registry().
        env.pop("MUD_REGISTRY", None)
        # Never the network: the built-in index unless a test names a source of its own.
        env["MUD_INDEX"] = "builtin"
        if self._registry:
            env["MUD_REGISTRY"] = str(self._registry)
        # Use the machine's own tools when present so that tests download nothing.
        for variable, tool in (("MUD_CMAKE", "cmake"), ("MUD_NINJA", "ninja")):
            if variable not in env:
                found = shutil.which(tool)
                if found:
                    env[variable] = found
        return env

    def mud(self, *args, cwd=None, env=None, stdin=None, timeout=600):
        """Runs the mud binary. Returns a Completed with code, out and err."""
        result = subprocess.run(
            [str(MUD_BINARY), *map(str, args)],
            cwd=str(cwd or self.tmp),
            env=env or self.env(),
            input=stdin,
            capture_output=True,
            encoding="utf-8",  # what mud writes, on Windows too; a compiler may write another
            errors="replace",
            timeout=timeout,
        )
        return Completed(result.returncode, result.stdout, result.stderr)

    def cmake_version(self):
        """(major, minor) of the CMake the tests build with."""
        cmake = self.env().get("MUD_CMAKE") or "cmake"
        out = subprocess.run([cmake, "--version"], capture_output=True, text=True).stdout
        return tuple(int(part) for part in out.split()[2].split(".")[:2])

    def isolate(self, proj):
        """Gives a CMake project the mud.toml of an isolated build: without one it is built as
        CMake builds it on this machine (docs/contracts/wrapped.md). Named after its folder, as
        a project with no mud.toml is in messages."""
        self.assertOk(self.mud("init", "--isolated", "--no-agents", "--name", proj.name, cwd=proj))

    # Fixture libraries: docs/contracts/testing.md, "Testing dependencies without the network".

    def _copy_lib(self, lib, target):
        """Copies tests/fixtures/libs/<lib> to target. In its text files, @LIBS@ becomes the
        file:// URL of <tmp>/libs, where lib_repo puts the repositories."""
        shutil.copytree(FIXTURES / "libs" / lib, target)
        libs_url = (self.tmp / "libs").as_uri().encode()
        for path in target.rglob("*"):
            if path.is_file() and not path.is_symlink():
                content = path.read_bytes()
                if b"@LIBS@" in content and b"\0" not in content:
                    path.write_bytes(content.replace(b"@LIBS@", libs_url))

    def _git(self, cwd, *args):
        """Runs git in cwd, untouched by the settings and the repository of whoever runs the
        tests. Returns its stdout without the final newline."""
        env = {name: value for name, value in os.environ.items() if not name.startswith("GIT_")}
        env.update(
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_CONFIG_NOSYSTEM="1",
            GIT_AUTHOR_NAME="mud tests",
            GIT_AUTHOR_EMAIL="tests@mud.invalid",
            GIT_COMMITTER_NAME="mud tests",
            GIT_COMMITTER_EMAIL="tests@mud.invalid",
        )
        result = subprocess.run(
            ["git", *map(str, args)], cwd=str(cwd), env=env, capture_output=True, text=True
        )
        if result.returncode != 0:
            raise AssertionError(f"git {' '.join(map(str, args))} failed:\n{result.stderr}")
        return result.stdout.rstrip("\n")

    def lib_repo(self, lib, tag="v1", branch="main"):
        """Makes the fixture library tests/fixtures/libs/<lib> a git repository in
        <tmp>/libs/<lib>, with one commit that `branch` and the tag `tag` point at.
        Returns its file:// URL and the commit."""
        repo = self.tmp / "libs" / lib
        self._copy_lib(lib, repo)
        self._git(repo, "init", "--quiet")
        self._git(repo, "symbolic-ref", "HEAD", f"refs/heads/{branch}")
        # Any commit can be fetched by its hash, as from the hosts of real libraries.
        self._git(repo, "config", "uploadpack.allowAnySHA1InWant", "true")
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--message", f"{lib} {tag}")
        self._git(repo, "tag", tag)
        return repo.as_uri(), self._git(repo, "rev-parse", "HEAD")

    def lib_commit(self, lib, files):
        """Adds a commit to the repository lib_repo made, after writing the files of a
        {relpath: content} mapping into it. The branch moves; the tag stays. Returns the new
        commit."""
        repo = self.make_project(Path("libs") / lib, files)
        self._git(repo, "add", "--all")
        self._git(repo, "commit", "--quiet", "--allow-empty", "--message", f"{lib} changed")
        return self._git(repo, "rev-parse", "HEAD")

    def lib_archive(self, lib):
        """Packs the fixture library into <tmp>/archives/<lib>.tar.gz, as one top-level folder
        named <lib>. Returns the archive's file:// URL and its SHA-256, which is the same each time:
        no time of its making is in it."""
        staged = self.tmp / "archives" / lib
        self._copy_lib(lib, staged)
        archive = self.tmp / "archives" / f"{lib}.tar.gz"
        def without_time(member):
            member.mtime = 0
            return member

        with gzip.GzipFile(archive, "wb", mtime=0) as packed, tarfile.open(fileobj=packed, mode="w") as tar:
            tar.add(staged, arcname=lib, filter=without_time)
        shutil.rmtree(staged)
        return archive.as_uri(), hashlib.sha256(archive.read_bytes()).hexdigest()

    def registry(self, entries):
        """Makes <tmp>/registry the index of this test: self.env() sets MUD_REGISTRY to it.
        `entries` maps each package name to the keys of its entry (docs/contracts/index.md) as a
        dictionary, or to a list of them, one for each version; `name` is filled in. A later call
        replaces the whole index. Returns the folder."""
        folder = self.tmp / "registry"
        if folder.exists():
            shutil.rmtree(folder)
        folder.mkdir()
        write_index(folder, entries)
        self._registry = folder
        return folder

    def registry_text(self, name):
        """What mud.lock records of the entry of `name` in the index registry() wrote: of its
        newest version."""
        return entry_text(read_entries(self._registry)[name][-1])

    def entries(self, name):
        """The store entries of package `name` in this test's MUD_HOME, sorted by folder name:
        each an Entry with `path` and `meta`, the parsed .mud-meta.json. A folder without that
        file is not an entry (docs/contracts/store.md)."""
        found = []
        for folder in sorted((self.home / "store").glob("*")):
            meta = folder / ".mud-meta.json"
            if re.fullmatch(re.escape(name) + "-[0-9a-f]{16}", folder.name) and meta.is_file():
                found.append(Entry(folder, json.loads(meta.read_text(encoding="utf-8"))))
        return found

    def assertOk(self, completed):
        self.assertEqual(completed.code, 0, msg=repr(completed))

    def assertRunsAgain(self, project, out, env=None):
        """After a `mud run` that worked: with what it left in .mud, a second one works too, with
        the same output and nothing configured again, and `mud status` reads it."""
        again = self.mud("run", cwd=project, env=env)
        self.assertOk(again)
        self.assertEqual(again.out, out, msg=repr(again))
        self.assertNotIn("Configuring", again.err, msg=repr(again))
        self.assertOk(self.mud("status", cwd=project, env=env))

    def assertExit(self, completed, code):
        self.assertEqual(completed.code, code, msg=repr(completed))

    def assertFailed(self, completed):
        self.assertNotEqual(completed.code, 0, msg=repr(completed))

    def assertErrorFormat(self, completed, require_help=False):
        """Checks cli.md error format: 'error: <msg>' and optional '  help: <hint>' on stderr."""
        lines = completed.err.splitlines()
        error_lines = [line for line in lines if line.startswith("error: ")]
        self.assertTrue(
            error_lines,
            msg=f"expected 'error: <message>' on stderr\n{completed!r}",
        )
        message = error_lines[-1][len("error: "):]
        self.assertTrue(message, msg=f"empty error message\n{completed!r}")
        # A message may start with a path, which on Windows starts with a drive letter.
        self.assertFalse(
            message[0].isupper() and message[1:2] != ":",
            msg=f"error message must start lower-case: {message!r}\n{completed!r}",
        )
        self.assertFalse(
            message.endswith("."),
            msg=f"error message must not end with a full stop: {message!r}\n{completed!r}",
        )
        help_lines = [line for line in lines if line.startswith("  help: ")]
        if require_help:
            self.assertTrue(
                help_lines,
                msg=f"expected '  help: <what to do>' on stderr\n{completed!r}",
            )
            self.assertTrue(
                help_lines[-1][len("  help: "):].strip(),
                msg=f"empty help line\n{completed!r}",
            )
        return error_lines[-1], (help_lines[-1] if help_lines else None)

    def assertStatusLine(self, completed, verb):
        """Checks cli.md status line format: verb right-aligned to 12 columns + space on stderr."""
        prefix = f"{verb:>12} "
        matched = any(line.startswith(prefix) for line in completed.err.splitlines())
        self.assertTrue(
            matched,
            msg=f"expected status line starting with {prefix!r} on stderr\n{completed!r}",
        )

    def assertNoAnsi(self, completed):
        self.assertNotIn("\x1b[", completed.out, msg=repr(completed))
        self.assertNotIn("\x1b[", completed.err, msg=repr(completed))

    def make_project(self, name, files):
        """Creates a project folder under self.tmp/<name> from a {relpath: content} mapping."""
        root = self.tmp / name
        root.mkdir(parents=True, exist_ok=True)
        for rel, content in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8")
        return root

    def project_entries(self, root, ignore_mud=True):
        """Returns relative POSIX paths of all files and directories under root."""
        root = Path(root)
        entries = set()
        for path in root.rglob("*"):
            rel = path.relative_to(root)
            if ignore_mud and rel.parts and rel.parts[0] == ".mud":
                continue
            entries.add(rel.as_posix())
        return entries
