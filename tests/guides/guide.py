"""A page of the documents, played as its reader plays it: its commands typed in order in a new
folder, its files written with the content it shows, and what is printed compared with what it shows.

The page is never changed for the test. What it takes as given (a library at example.com, a project
that is there already) is made by pages.py, and what a machine or a day changes is allowed for by
the rules below, for every line of every page alike."""

import contextlib
import difflib
import functools
import http.server
import os
import re
import shutil
import signal
import stat
import subprocess
import sys
import threading
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(REPO / "site"), str(REPO / "tests" / "e2e")]
from build import code_blocks  # noqa: E402

WINDOWS = os.name == "nt"
MACOS = sys.platform == "darwin"
LINUX = sys.platform == "linux"
SYSTEM = "Windows" if WINDOWS else "macOS" if MACOS else "Linux"
RAW = "https://raw.githubusercontent.com/flicksell/mudskipper/main/"
ANY = "..."  # in a page: what is left out, some lines or a part of one

# What may differ between a page and a machine, in the order the rules are applied. Both sides go
# through all of them. A rule is for every page: none is for a line that happens to differ.
RULES = [
    # Colours and the end of a line.
    (re.compile(r"\x1b\[[0-9;]*m|[ \t\r]+$", re.M), ""),
    # The pages show a Mac's names of files. On Windows an object is .obj, a program .exe, a static
    # library x.lib, and Ninja writes paths with a backslash.
    *([(re.compile(r"(?<=[\w.:;~#&)])\\(?=[\w.])"), "/"),
       (re.compile(r"\.obj\b"), ".o"),
       (re.compile(r"\blib/(?!lib)([\w-]+)\.lib\b"), r"lib/lib\1.a"),
       (re.compile(r"(\bbin/[\w-]+|CXX executable [\w-]+|CXX shared library [\w-]+)\.exe\b"), r"\1")] if WINDOWS else []),
    # A shared library ends in .dylib, .so or .dll.
    (re.compile(r"\b(?:lib/lib|bin/(?:lib)?)([\w-]+)\.(?:dylib|so|dll)\b"), r"<\1, shared>"),
    # A folder of a machine, up to its last part when that part is a file with an ending.
    (re.compile(r"(?:\.\.\.(?=/)|(?<![\w.:/<>~$}-])/|\b[A-Za-z]:/|~/)[\w.+@~;-]*(?:/[\w.+@~;-]+)*(?<![;.])/?"), "<path>"),
    # `mud compare` names the system it is on.
    (re.compile(r"(?<= build on )(?:macos|windows|linux)\b"), "<system>"),
    # The index grows.
    (re.compile(r"\b\d+(?= libraries, as old as)"), "<count>"),
    # Hashes and commits.
    (re.compile(r"\b[0-9a-f]{10,64}\b"), "<hash>"),
    # Times.
    (re.compile(r"\b\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d+"), "<date>"),
    (re.compile(r"\b\d+(?:\.\d+)?(?= ?s(?:ec)?\b)"), "<time>"),
    # Versions, as 1.4 or 12.2.1, and as the number that a header gives.
    (re.compile(r"(?<![\w.])(v?)\d+(?:\.\d+)+\b|\b\d{5,}\b"), r"\1<version>"),
    # CTest before 4 also counts the tests that failed, when none did.
    (re.compile(r"(?<=tests passed), 0 tests failed(?= out of)"), ""),
    # CTest fills the line with dots, and columns are as wide as what is in them.
    (re.compile(r"\.{4,}"), "<dots>"),
    (re.compile(r"(?<=\S) {2,}"), "  "),
    # Ninja numbers what it runs, side by side: the number of a step says nothing.
    (re.compile(r"^\[\d+/(\d+)\]", re.M), r"[*/\1]"),
]


# Steps of Ninja's, and downloads.
SIDE_BY_SIDE = re.compile(r"\[\*/| Downloading ")


def plain(text):
    for pattern, by in RULES:
        text = pattern.sub(by, text)
    if WINDOWS:  # a source of mud's own for each program, as docs/platforms.md says
        for of in set(re.findall(r"^\[\*/(\d+)\] .*mud-no-window", text, re.M)):
            text, own = re.subn(rf"^\[\*/{of}\] .*mud-no-window.*\n", "", text, flags=re.M)
            text = re.sub(rf"^\[\*/{of}\]", f"[*/{int(of) - own}]", text, flags=re.M)
    # What runs side by side ends in any order.
    lines, together = [], []
    for line in [*text.split("\n"), None]:
        if line is not None and SIDE_BY_SIDE.match(line):
            together.append(line)
            continue
        lines += sorted(together)
        together = []
        if line is not None:
            lines.append(line)
    return "\n".join(lines).strip("\n")


def matches(page, printed):
    """Whether `printed` is what the page shows: every line, but where the page has `...`."""
    pattern = ""
    for line in plain(page).split("\n"):
        if line.strip() == ANY:
            pattern += r"(?:.*\n)*?"
        else:
            pattern += r".*".join(re.escape(part) for part in line.split(ANY)) + r"\n"
    return re.fullmatch(pattern, plain(printed) + "\n") is not None


def quoted(page, printed):
    """Whether the lines that the page quotes are in `printed`, one after another."""
    return matches(f"{ANY}\n{page.rstrip()}\n{ANY}", printed)


def difference(page, printed):
    lines = difflib.unified_diff(plain(page).split("\n"), plain(printed).split("\n"), "page", "printed", lineterm="", n=1)
    return "\n".join(list(lines)[2:])


class Problem(Exception):
    pass


class Guide:
    def __init__(self, page, mud, root, offline=False):
        self.page, self.mud, self.root = page, Path(mud), Path(root)
        self.offline = offline
        self.text = (REPO / page).read_text(encoding="utf-8")
        self.blocks = code_blocks(self.text)
        self.block = self.blocks[0]  # the one being played
        self.fate = {}  # the line of a block -> "played", or why it is not
        self.problems = []  # (heading, line, what the page says, what happened)
        self.log = []
        self.root.mkdir(parents=True)
        home = self.root / "home"
        (home / "AppData" / "Local").mkdir(parents=True)
        self.home = home
        self.work = self.root / "work"
        self.work.mkdir()
        self.cwd = self.work
        self.env = {name: value for name, value in os.environ.items()
                    if not re.match(r"MUD_|PSModulePath$|CC$|CXX$|C(XX)?FLAGS$|CMAKE_|GIT_", name, re.I)}
        # A new user: nothing in the home folder but git's settings.
        self.env.update(HOME=str(home), USERPROFILE=str(home), LOCALAPPDATA=str(home / "AppData" / "Local"),
                        NO_COLOR="1", PATH=str(self.mud.parent) + os.pathsep + os.environ["PATH"])
        self.mud_home = home / "AppData" / "Local" / "mud" if WINDOWS else home / ".mud"
        self.server = self.root / "example.com"
        self.server.mkdir()
        self.git_settings = {}
        self.redirect(self.server.as_uri() + "/", "https://example.com/")
        if offline:  # the index of this checkout in place of GitHub's, and the machine's CMake
            self.index()
            for variable, tool in (("MUD_CMAKE", "cmake"), ("MUD_NINJA", "ninja")):
                if shutil.which(tool):
                    self.env[variable] = shutil.which(tool)

    # ---------------------------------------------------------------- what the reader does

    def __iter__(self):
        """The page's blocks. One that nothing was done with is a problem: a page that grows is
        not to be half played."""
        for block in self.blocks:
            self.block = block
            try:
                yield block
            except GeneratorExit:
                raise
            if block.line not in self.fate:
                self.problem("(this block)", "tests/guides/pages.py does not say how to play it")

    def problem(self, says, happened):
        self.say(f"!!!!! the page: {says}\n!!!!! happened: {happened}")
        self.problems.append((self.block.heading, self.block.line, says, happened))

    def say(self, text):
        self.log.append(text.rstrip("\n"))

    def played(self):
        self.fate[self.block.line] = "played"

    def leave(self, why):
        """Not played, and why."""
        self.fate[self.block.line] = why

    def shell(self, line):
        # What the pages write as https://example.com is a folder of this test, for git by its own
        # settings and for a download by the server.
        line = re.sub(r"https://example\.com/(?=[\w./-]*\.(?:gz|zip|txt)\b)", self.url + "/", line)
        if WINDOWS:
            return ["powershell.exe", "-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command",
                    f"[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)\n{line}\n"
                    "if (-not $?) { if ($LASTEXITCODE) { exit $LASTEXITCODE } else { exit 1 } }"]
        return ["bash", "-c", line]

    def run(self, line, timeout=3600, **env):
        """Types a line and returns (what was printed, the exit code)."""
        if line.startswith("cd ") and "\n" not in line and "&" not in line:
            self.cwd = (self.cwd / line[3:].strip()).resolve()
            self.say(f"$ {line}")
            if not self.cwd.is_dir():
                raise Problem(f"`{line}`: there is no such folder")
            return "", 0
        started = time.monotonic()
        try:
            done = subprocess.run(self.shell(line), cwd=self.cwd, env={**self.env, **env}, stdin=subprocess.DEVNULL,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
            out, code = done.stdout.decode("utf-8", "replace").replace("\r\n", "\n"), done.returncode
        except subprocess.TimeoutExpired as late:
            out, code = (late.stdout or b"").decode("utf-8", "replace") + f"\n(did not end in {timeout} s)", -1
        out = out.replace(self.url, "https://example.com")
        self.say(f"{self.cwd}$ {line}\n{out.rstrip()}\n[exit {code}, {time.monotonic() - started:.1f} s]")
        return out, code

    @contextlib.contextmanager
    def background(self, line, url):
        """A server that another terminal runs, from when it answers until the end of the block."""
        with open(self.root / "server.log", "wb") as log, subprocess.Popen(
                self.shell(line), cwd=self.cwd, env=self.env, stdin=subprocess.DEVNULL, stdout=log,
                stderr=subprocess.STDOUT, start_new_session=not WINDOWS) as server:
            for _ in range(600):
                with contextlib.suppress(OSError), urllib.request.urlopen(url, timeout=5):
                    break
                time.sleep(0.2)
            try:
                yield
            finally:
                if WINDOWS:
                    subprocess.run(["taskkill", "/T", "/F", "/PID", str(server.pid)], capture_output=True)
                else:
                    os.killpg(server.pid, signal.SIGINT)

    def told(self, line, where=None, code=0, has=()):
        """A command that the page gives in its text, not in a block. It has to be there."""
        if f"`{where or line}`" not in self.text and (where or line) not in self.text:
            self.problem(line, "the page no longer says this")
        return self.expect(line, code, has)

    def expect(self, line, code=0, has=()):
        out, got = self.run(line)
        if (got == 0) != (code == 0) or (code and code is not True and got != code):
            self.problem(f"`{line}`", f"exit {got}:\n{tail(out)}")
        for part in [has] if isinstance(has, str) else has:
            if plain(part) not in plain(out):
                self.problem(f"`{line}` says `{part}`", tail(out))
        return out

    def play(self, block=None, only=lambda line: True):
        """Types the commands of a transcript and compares what each prints."""
        block = block or self.block
        self.played()
        for command, shown in transcript(block.text):
            out, code = self.run(command)
            shown = "\n".join(line for line in shown.split("\n") if only(line))
            if (code != 0) != bool(re.search(r"^error: |did not", shown, re.M) or "expected a number" in shown or re.search(r"^\d+ differences? in the ", shown, re.M) is not None):
                self.problem(f"`{command}`", f"exit {code}:\n{tail(out)}")
            elif shown.strip() and not matches(shown, "\n".join(line for line in out.split("\n") if only(line))):
                self.problem(f"`{command}` prints\n{shown.rstrip()}", difference(shown, out))

    def sh(self, block=None):
        """Runs a block for the shell of this system."""
        block = block or self.block
        if (block.lang == "powershell") != WINDOWS:
            return self.leave(f"for another shell than that of {SYSTEM}")
        self.played()
        line = block.text.strip()
        if RAW in line:  # mud as it is here, not the newest release
            line = line.replace(RAW, self.url + "/")
        return self.expect(line)

    def shows(self, printed, only=lambda line: True):
        """The page quotes these lines of what is printed."""
        self.played()
        text = "".join(line for line in self.block.text.splitlines(True) if only(line))
        if not quoted(text, printed):
            self.problem(f"prints\n{text.rstrip()}", tail(printed))

    def message(self, said, printed):
        """The page has this message in its text; what stands in <> there is a name or a path."""
        if said not in self.text:
            self.problem(said, "the page no longer says this")
        self.played()
        pattern = ".*".join(re.escape(plain(part)) for part in re.split(r"<\w+>", said))
        if not re.search(pattern, plain(printed)):
            self.problem(f"says `{said}`", tail(printed))

    def write(self, name, text=None):
        """Writes a file with the content of the block, or what comes before it on the page."""
        if text is None:
            self.played()
            text = self.block.text
        path = self.cwd / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8", newline="\n")
        # mud sees a change by the time of the file, as every build tool does.
        self.say(f"(writes {path})\n{text}")

    def append(self, name, text=None):
        if text is None:
            self.played()
            text = self.block.text
        self.write(name, (self.cwd / name).read_text(encoding="utf-8") + "\n" + text)

    def wrote(self, name="mud.toml"):
        """The page shows what is in a file that mud wrote: all of it, or the lines it is about."""
        self.played()
        text = (self.cwd / name).read_text(encoding="utf-8").replace(self.url, "https://example.com")
        if not quoted(self.block.text.replace("\n", f"\n{ANY}\n"), text):
            self.problem(f"{name} has\n{self.block.text.rstrip()}", f"it has\n{text}")

    def named(self):
        """The file that the page says a block is: in the line before it, or in its first one."""
        found = re.fullmatch(r"(?:.* )?`([\w./-]+\.[\w]+)`:", self.block.before) \
            or re.match(r"# ([\w./-]+\.\w+)\n", self.block.text)
        return found and found[1]

    def new(self, line="mud new hello", where=None):
        """A new project beside the others, for what comes next: the folder it is in."""
        self.cwd = self.work / (where or f"part-{len(list(self.work.iterdir())) + 1}")
        self.cwd.mkdir(parents=True, exist_ok=True)
        if line:
            self.expect(line)
            name = re.match(r"mud new (\S+)", line)
            if name:
                self.cwd /= name[1]
        return self.cwd

    # ---------------------------------------------------------------- what the page takes as given

    def ready(self):
        """mud has built something before."""
        if self.offline:
            return
        self.new(where="before")
        out, code = self.run("mud build")
        if code:
            raise Problem(f"a new project does not build:\n{out}")
        self.cwd = self.work

    def redirect(self, to, of):
        self.git_settings[to] = of
        lines = ["[user]\n\tname = Ada\n\temail = ada@example.com\n[init]\n\tdefaultBranch = main\n[protocol \"file\"]\n\tallow = always\n",
                 "[core]\n\tautocrlf = false\n"]
        lines += [f'[url "{new}"]\n\tinsteadOf = {old}\n' for new, old in self.git_settings.items()]
        (self.home / ".gitconfig").write_text("".join(lines), encoding="utf-8")

    def git(self, folder, *arguments):
        done = subprocess.run(["git", *arguments], cwd=folder, env=self.env, capture_output=True, text=True)
        if done.returncode:
            raise Problem(f"git {arguments}: {done.stderr}")
        return done.stdout.strip()

    def library(self, name, files, tag=None):
        """A git repository at https://example.com/<name>.git, or the next commit of it."""
        folder = self.server / f"{name}.git"
        fresh = not folder.exists()
        for path, text in files.items():
            (folder / path).parent.mkdir(parents=True, exist_ok=True)
            (folder / path).write_text(text, encoding="utf-8", newline="\n")
        if fresh:
            self.git(folder, "init", "-q")
            self.git(folder, "config", "uploadpack.allowAnySHA1InWant", "true")
        self.git(folder, "add", "--all")
        self.git(folder, "commit", "-q", "--allow-empty", "-m", "A change")
        if tag:
            self.git(folder, "tag", "--force", tag)
        return folder

    def archive(self, name, files, programs=()):
        """https://example.com/<name>.tar.gz, with one folder at its top."""
        staged = self.root / "staged"
        for path, text in files.items():
            (staged / name / path).parent.mkdir(parents=True, exist_ok=True)
            (staged / name / path).write_text(text, encoding="utf-8", newline="\n")
        for path in programs:
            (staged / name / path).chmod(0o755)
        shutil.make_archive(str(self.server / name), "gztar", staged, name)
        remove(staged)

    def index(self):
        """GitHub's index, from the copy in this checkout, for a machine without a network."""
        folder = self.root / "index"
        shutil.copytree(REPO / "index", folder)
        self.git(folder, "init", "-q")
        self.git(folder, "add", "--all")
        self.git(folder, "commit", "-q", "-m", "The index")
        self.redirect(folder.as_uri(), "https://github.com/flicksell/mudskipper-index")

    @contextlib.contextmanager
    def serving(self):
        self.stalled = Quiet.stalled = set()
        handler = functools.partial(Quiet, directory=str(self.server))
        with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            self.url = f"http://127.0.0.1:{server.server_address[1]}"
            threading.Thread(target=server.serve_forever, daemon=True).start()
            for name in ("install.sh", "install.ps1"):
                shutil.copy(REPO / name, self.server)
            yield self
            server.shutdown()


@contextlib.contextmanager
def held(path):
    """The file open as a program of Windows holds it that shares it with nobody."""
    import ctypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.restype = ctypes.c_void_p
    handle = kernel.CreateFileW(str(path), 0x80000000, 0, None, 3, 0, None)
    if handle in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        kernel.CloseHandle(ctypes.c_void_p(handle))


class Quiet(http.server.SimpleHTTPRequestHandler):
    stalled = set()  # what the server begins to send, and never does

    def do_GET(self):
        if self.path in self.stalled:
            self.send_response(200)
            self.send_header("Content-Length", "1000000")
            self.end_headers()
            self.wfile.write(b"a beginning")
            self.wfile.flush()
            while self.path in self.stalled:
                time.sleep(0.5)
        else:
            super().do_GET()

    def log_message(self, *_):
        pass


def transcript(text):
    """The commands of a session, each with the lines that the page shows under it."""
    found = []
    for line in text.splitlines():
        if line.startswith("$ "):
            found.append([line[2:], ""])
        elif found:
            found[-1][1] += line + "\n"
    return found


def tail(text, lines=25):
    kept = text.rstrip().split("\n")
    return "\n".join(["(...)"] * (len(kept) > lines) + kept[-lines:])


def remove(folder):
    """What mud keeps is read-only."""
    def again(function, name, _):
        for path in (Path(name).parent, Path(name)):
            with contextlib.suppress(OSError):
                path.chmod(stat.S_IRWXU)
        with contextlib.suppress(OSError):
            function(name)
    if folder.exists():
        shutil.rmtree(folder, onerror=again)
