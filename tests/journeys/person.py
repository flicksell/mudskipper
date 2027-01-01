"""A person at a terminal who works on a project: types commands, writes files, reads what is shown.

On Windows the commands are typed into PowerShell in a console window (tests/first_hour/playing.py);
elsewhere into the system's shell in a terminal. What was shown is kept as a transcript, and a
command that ends or answers otherwise than the person expects is a problem."""

import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
WINDOWS = os.name == "nt"
SYSTEM = {"win32": "windows", "darwin": "macos"}.get(sys.platform, "linux")
TIMEOUT = 2400  # the first build of a large library, on a slow machine

if WINDOWS:
    sys.path.insert(0, str(REPO / "tests" / "first_hour"))
    import playing

ESCAPES = re.compile(r"\x1b(\[[0-?]*[ -/]*[@-~]|\][^\x07\x1b]*(\x07|\x1b\\)|[=>()][0-9A-B]?)")


class Shown:
    def __init__(self, code, text, seconds):
        self.code = code
        self.text = text
        self.seconds = seconds


class Terminal:
    """A command in a terminal of its own on Linux and macOS; `wait()` gives what it showed."""

    def __init__(self, line, cwd, env, timeout):
        import fcntl
        import pty
        import struct
        import termios

        self.start = time.monotonic()
        ours, theirs = pty.openpty()
        fcntl.ioctl(theirs, termios.TIOCSWINSZ, struct.pack("HHHH", 50, 160, 0, 0))
        shell = "/bin/zsh" if SYSTEM == "macos" else "/bin/bash"

        def begin():
            os.setsid()
            fcntl.ioctl(0, termios.TIOCSCTTY, 0)

        self.process = subprocess.Popen([shell, "-c", line], cwd=cwd, env=env, stdin=theirs, stdout=theirs,
                                        stderr=theirs, preexec_fn=begin)
        os.close(theirs)
        self.ours = ours
        self.timeout = timeout
        self.read = bytearray()
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        while True:
            try:
                part = os.read(self.ours, 65536)
            except OSError:  # Linux says so when the last program has closed the terminal
                return
            if not part:
                return
            self.read += part

    def interrupt(self):
        os.write(self.ours, b"\x03")

    def wait(self):
        try:
            code = self.process.wait(self.timeout)
        except subprocess.TimeoutExpired:
            os.killpg(self.process.pid, signal.SIGKILL)
            self.process.wait()
            code = "it did not end"
        self.reader.join(5)
        os.close(self.ours)
        return Shown(code, screen(self.read.decode("utf-8", "replace")), round(time.monotonic() - self.start, 1))


def screen(text):
    """What is left to read of `text`: no colours, and of a line that was written over the last."""
    lines = ESCAPES.sub("", text).replace("\r\n", "\n").split("\n")
    return "\n".join(line.rstrip("\r").rsplit("\r", 1)[-1] for line in lines)


class Person:
    def __init__(self, journey, mud, folder, out):
        self.journey = journey
        self.files = HERE / journey
        self.cwd = folder / "work" / journey
        self.cwd.mkdir(parents=True)
        self.signal = folder / f"{journey}.stop"  # Windows: Ctrl-C is pressed when it is there
        self.transcript = out / f"{journey}.txt"
        self.commands = []  # (line, exit code, seconds)
        self.problems = []
        if WINDOWS:
            self.env = playing.new_window()
            self.env["PATH"] = f"{mud.parent};{self.env['PATH']}"
        else:
            kept = ("HOME", "USER", "LOGNAME", "TMPDIR", "SHELL")
            self.env = {name: os.environ[name] for name in kept if name in os.environ}
            self.env.update(TERM="xterm-256color", LANG="C.UTF-8" if SYSTEM == "linux" else "en_US.UTF-8",
                            PATH=f"{mud.parent}:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin")
        self.env["MUD_HOME"] = str(folder / "home")
        if os.environ.get("MUD_INDEX"):  # a change of the index, tried before it is merged
            self.env["MUD_INDEX"] = os.environ["MUD_INDEX"]

    # ------------------------------------------------------------ what the person does

    def run(self, line, code=0, has=(), lacks=(), timeout=TIMEOUT):
        """Types `line` and reads the answer. `code`: the exit code, or a set of those that are fine."""
        return self._read(line, self._type(line, timeout), code, has, lacks)

    def start(self, line, port, timeout=300):
        """Types `line`, which goes on running, and waits until something answers at `port`."""
        import socket

        self.signal.unlink(missing_ok=True)
        typed = self._type(line, timeout, stop=self.signal)
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                socket.create_connection(("127.0.0.1", port), 1).close()
                break
            except OSError:
                time.sleep(0.2)
        else:
            self.problem(line, f"nothing answers at port {port}")
        return line, typed

    def stop(self, started, code=0, has=(), lacks=()):
        """Ctrl-C in the terminal where `started` runs."""
        line, typed = started
        if WINDOWS:
            self.signal.touch()
        else:
            typed.interrupt()
        return self._read(f"{line}   (then Ctrl-C)", typed, code, has, lacks)

    def finish(self, started, code=0, has=(), lacks=()):
        """Waits for `started` to end by itself."""
        return self._read(started[0], started[1], code, has, lacks)

    def cd(self, folder):
        self.cwd = Path(os.path.normpath(self.cwd / folder))
        self.say(f"\n(goes to {self.cwd})")

    def take(self, *names, version="."):
        """Writes the files of the journey's folder under their own names; `version`: a folder in it."""
        for name in names:
            self.write(name, (self.files / version / name).read_text(encoding="utf-8"))

    def write(self, name, text):
        path = self.cwd / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8", newline="\n")
        self.say(f"\n(writes {name})")

    def edit(self, name, old, new):
        text = (self.cwd / name).read_text(encoding="utf-8")
        if text.count(old) != 1:
            raise ValueError(f"{name} has {old!r} {text.count(old)} times")
        (self.cwd / name).write_text(text.replace(old, new), encoding="utf-8", newline="\n")
        self.say(f"\n(in {name}: {old!r} becomes {new!r})")

    def rename(self, old, new):
        (self.cwd / old).rename(self.cwd / new)
        self.say(f"\n(renames {old} to {new})")

    def delete(self, name):
        (self.cwd / name).unlink()
        self.say(f"\n(deletes {name})")

    def program(self, name, profile="dev"):
        """A program that was built, as it is typed."""
        return f".\\.mud\\build\\{profile}\\bin\\{name}.exe" if WINDOWS else f".mud/build/{profile}/bin/{name}"

    def typed(self, path):
        """A program at `path`, given with `/` and without `.exe`, as it is typed."""
        return ".\\" + path.replace("/", "\\") + ".exe" if WINDOWS else path

    def holds(self, name, has=(), lacks=()):
        """Looks into a program for texts that have to be in it, or must not."""
        path = self.cwd / name
        if not path.is_file():
            return self.problem(name, "is not there")
        content = path.read_bytes()
        self.say(f"\n(looks for {[*has, *lacks]} in {name})")
        for part in has:
            if part.encode() not in content:
                self.problem(name, f"does not hold `{part}`")
        for part in lacks:
            if part.encode() in content:
                self.problem(name, f"holds `{part}`")

    def breaks(self, name, old, new, has):
        """A slip in the code, the error that is read, and the repair."""
        self.edit(name, old, new)
        self.run("mud build", code=1, has=[name.rsplit("/", 1)[-1], *has])
        self.edit(name, new, old)
        self.run("mud build", has=["Finished dev"])

    def ends_the_day(self, packages, brought=(), tests=True):
        """What is done before a commit: a look at the libraries, `brought` being those that others
        bring, and a build from nothing."""
        self.run("mud update", has=["Updating nothing: mud.lock is up to date"])
        self.run("mud status", has=packages)
        self.run("mud tree", has=[*packages, *brought])
        self.run("mud clean")
        self.run("mud build", has=["Finished dev"], lacks=["Fetching", "Resolving"])
        if tests:
            self.run("mud test", has=["100% tests passed"], lacks=["Configuring", "Building"])

    # ------------------------------------------------------------ what is written down

    def say(self, text):
        with open(self.transcript, "a", encoding="utf-8") as out:
            out.write(text.rstrip("\n") + "\n")

    def problem(self, line, text):
        self.say(f"!!!!! {text}")
        self.problems.append((line, text))

    def _type(self, line, timeout, stop=None):
        if WINDOWS:
            shell = playing.SHELLS["PowerShell"][0]
            return playing.windows_screen.Screen(shell(line), cwd=self.cwd, env=self.env, timeout=timeout,
                                                 interrupt_at=str(stop) if stop else None)
        return Terminal(line, self.cwd, self.env, timeout)

    def _read(self, line, typed, code, has, lacks):
        shown = typed.wait()
        self.say(f"\n{self.cwd}$ {line}\n{shown.text.rstrip()}\n[exit {shown.code}, {shown.seconds} s]")
        self.commands.append((line, shown.code, shown.seconds))
        if shown.code not in (code if isinstance(code, (set, range)) else {code}):
            self.problem(line, f"exit {shown.code}")
        for part in has:
            if part not in shown.text:
                self.problem(line, f"does not say `{part}`")
        for part in lacks:
            if part in shown.text:
                self.problem(line, f"says `{part}`")
        if WINDOWS:
            for what, pattern in playing.NEVER.items():
                if pattern.search(shown.text):
                    self.problem(line, what)
        return shown


def git(cwd, *arguments):
    """git, as set up on the person's machine, for what a journey needs around the project."""
    subprocess.run([shutil.which("git"), "-c", "user.name=Ada", "-c", "user.email=ada@example.com",
                    "-c", "init.defaultBranch=main", *arguments], cwd=cwd, check=True, stdout=subprocess.DEVNULL)
