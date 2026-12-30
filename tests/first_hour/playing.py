"""What the sessions are played with: the shells of Windows, a session typed into them, and its transcript."""

import base64
import contextlib
import ctypes
import json
import os
import re
import subprocess
import sys
import threading
import time
import winreg
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tests" / "e2e"))

import windows_screen  # noqa: E402

PORT = 8765
SERVER = f"http://127.0.0.1:{PORT}"
RAW = "https://raw.githubusercontent.com/flicksell/mudskipper/main"
SHARED = Path("C:/first-hour")  # what both users read and write
STRANGER = "José Núñez"

# What no command may show, whatever it does.
NEVER = {
    "bytes shown in the wrong code page": re.compile("[├┬╬Γ]|Ã.|\ufffd"),
    "an escape sequence shown as text": re.compile("\x1b|←\\[|\\[1;3[0-9]m"),
}
# A path of Windows with both kinds of slashes, in a line of mud's own.
MIXED = re.compile(r"[A-Za-z]:\\[^\s`'\"<>|]*/|[A-Za-z]:/[^\s`'\"<>|]*\\")
SLOW = 90
# The characters that docs/troubleshooting.md says a project's path can have.
PROJECT_PATH = 145


def registry(root, path, name):
    try:
        with winreg.OpenKey(root, path) as key:
            return winreg.QueryValueEx(key, name)[0]
    except OSError:
        return ""


def new_window():
    """The environment of a window opened now, on a machine that has Git and Visual Studio and
    nothing else: the runner's own has CMake, Ninja, compilers and variables no user has."""
    kept = ("SystemRoot SystemDrive windir ComSpec PATHEXT OS TEMP TMP USERPROFILE USERNAME USERDOMAIN HOMEDRIVE "
            "HOMEPATH APPDATA LOCALAPPDATA ProgramData ALLUSERSPROFILE PUBLIC ProgramFiles ProgramFiles(x86) "
            "ProgramW6432 CommonProgramFiles CommonProgramFiles(x86) CommonProgramW6432 NUMBER_OF_PROCESSORS "
            "PROCESSOR_ARCHITECTURE PROCESSOR_IDENTIFIER PROCESSOR_LEVEL PROCESSOR_REVISION COMPUTERNAME").upper().split()
    env = {name: value for name, value in os.environ.items() if name.upper() in kept}
    root = env.get("SYSTEMROOT", "C:\\Windows")
    folders = [f"{root}\\System32", root, f"{root}\\System32\\Wbem", f"{root}\\System32\\WindowsPowerShell\\v1.0",
               "C:\\Program Files\\Git\\cmd"]
    user = os.path.expandvars(registry(winreg.HKEY_CURRENT_USER, "Environment", "Path"))
    folders += [folder for folder in user.split(";") if ".local" in folder or "WindowsApps" in folder]
    env["PATH"] = ";".join(folders)
    return env


def vswhere(*arguments):
    finder = "C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
    return subprocess.run([finder, "-nologo", *arguments], capture_output=True, text=True).stdout.strip()


def studio():
    return vswhere("-latest", "-products", "*", "-property", "installationPath")


# ---------------------------------------------------------------- shells


def powershell(line):
    script = f"{line}\nif (-not $?) {{ if ($LASTEXITCODE) {{ exit $LASTEXITCODE }} else {{ exit 1 }} }}\n"
    coded = base64.b64encode(script.encode("utf-16-le")).decode()
    return ["powershell.exe", "-NoLogo", "-NoProfile", "-ExecutionPolicy", "Bypass", "-EncodedCommand", coded]


def developer_powershell(line):
    # As the entry of the Start menu opens it: its default is a compiler for x86.
    start = f"& '{studio()}\\Common7\\Tools\\Launch-VsDevShell.ps1' -SkipAutomaticLocation | Out-Null"
    return powershell(f"{start}\n{line}")


def powershell_7(line):
    return ["C:\\Program Files\\PowerShell\\7\\pwsh.exe", *powershell(line)[1:]]


def cmd(line):
    return f'cmd.exe /d /s /c "{line}"'


def developer_cmd(line):
    return cmd(f'call "{studio()}\\Common7\\Tools\\VsDevCmd.bat" -no_logo && {line}')


def git_bash(line):
    return ["C:\\Program Files\\Git\\bin\\bash.exe", "--login", "-c", line]


SHELLS = {
    "PowerShell": (powershell, "PS {}> "),
    "Developer PowerShell": (developer_powershell, "Dev PS {}> "),
    "PowerShell 7": (powershell_7, "PS7 {}> "),
    "cmd.exe": (cmd, "{}>"),
    "Developer Command Prompt": (developer_cmd, "Dev {}>"),
    "Git Bash": (git_bash, "{} $ "),
}


# ---------------------------------------------------------------- transcripts


class Report:
    def __init__(self, out, title):
        self.out = out
        self.title = title
        self.rows = []
        self.problems = []
        out.mkdir(parents=True, exist_ok=True)

    def save(self):
        (self.out / f"{self.title}.json").write_text(
            json.dumps({"rows": self.rows, "problems": self.problems}, ensure_ascii=False), encoding="utf-8")


class Session:
    """Commands typed one after another: the folder, the variables and the shell are kept."""

    def __init__(self, report, name, shell, cwd, **variables):
        self.report = report
        self.name = name
        self.shell = shell
        self.cwd = Path(cwd)
        self.cwd.mkdir(parents=True, exist_ok=True)
        self.env = {**new_window(), **variables}
        self.file = report.out / f"{report.title} - {name}.txt"
        self.start = time.monotonic()
        self.older = False  # an older mud, whose lines are not held to NEVER and MIXED
        self.say(f"===== {name}: {shell}, user {os.environ.get('USERNAME')}, in {self.cwd}")
        for variable, value in variables.items():
            self.say(f"      {variable}={value}")

    def say(self, text):
        with open(self.file, "a", encoding="utf-8") as out:
            out.write(text.rstrip("\n") + "\n")

    def problem(self, line, text):
        self.say(f"!!!!! {text}")
        self.report.problems.append(f"{self.name}: `{line}`: {text}")

    def begin(self, line, timeout=420, interrupt_at=None):
        argv, _ = SHELLS[self.shell]
        return windows_screen.Screen(argv(line), cwd=self.cwd, env=self.env, timeout=timeout, interrupt_at=interrupt_at)

    def end(self, line, screen, code=0, has=(), lacks=(), slow=SLOW):
        """Writes down what `line` showed. `code`: the exit code, or None for any but 0."""
        shown = screen.wait()
        prompt = SHELLS[self.shell][1].format(self.cwd)
        self.say(f"\n{prompt}{line}\n{shown.text.rstrip()}\n[exit {shown.code}, {shown.seconds} s]")
        self.report.rows.append([self.name, line, shown.code, shown.seconds])
        if shown.timed_out:
            self.problem(line, "it did not end")
        elif (shown.code == 0) if code is None else (shown.code != code and code != "any"):
            self.problem(line, f"exit {shown.code}")
        for part in has:
            if part not in shown.text:
                self.problem(line, f"does not say `{part}`")
        for part in lacks:
            if part in shown.text:
                self.problem(line, f"says `{part}`")
        for what, pattern in ({} if self.older else NEVER).items():
            found = pattern.search(shown.text)
            if found:
                self.problem(line, f"{what}: {shown.text[max(0, found.start() - 30):found.end() + 30]!r}")
        for text in shown.text.splitlines():
            if MIXED.search(text) and "/showIncludes" not in text and not self.older:
                self.problem(line, f"a path with both slashes: {text.strip()[:200]}")
                break
        if shown.seconds > slow:
            self.problem(line, f"took {shown.seconds} s")
        return shown

    def run(self, line, timeout=420, interrupt_at=None, **expected):
        return self.end(line, self.begin(line, timeout, interrupt_at), **expected)

    def cd(self, folder):
        self.cwd = Path(os.path.normpath(self.cwd / folder))

    def write(self, name, text):
        path = self.cwd / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        self.say(f"\n(writes {name})")

    def note(self, text):
        self.say(f"\n----- {text}")


@contextlib.contextmanager
def held(path):
    """The file open as a program that shares it with nobody holds it: it cannot be deleted."""
    kernel = windows_screen._kernel()
    handle = kernel.CreateFileW(str(path), 0x80000000, 1, None, 3, 0, None)
    if handle in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        kernel.CloseHandle(ctypes.c_void_p(handle))


@contextlib.contextmanager
def scanner(root, seconds=0.3):
    """Opens each new file below `root` for a moment, as a virus scanner does."""
    ended = threading.Event()
    seen = set()

    def look():
        while not ended.is_set():
            for folder, _, files in os.walk(root):
                for name in files:
                    path = os.path.join(folder, name)
                    if path in seen or ended.is_set():
                        continue
                    seen.add(path)
                    if name.endswith((".exe", ".lib", ".obj", ".h", ".zip", ".cmake")) and len(seen) % 7 == 0:
                        threading.Thread(target=hold, args=(path,), daemon=True).start()
            ended.wait(0.05)

    def hold(path):
        with contextlib.suppress(OSError):
            with held(path):
                time.sleep(seconds)

    watcher = threading.Thread(target=look, daemon=True)
    watcher.start()
    try:
        yield
    finally:
        ended.set()
        watcher.join()


FMT_MAIN = '#include <fmt/core.h>\n\nint main() { fmt::print("hello from fmt {}\\n", FMT_VERSION); }\n'
TWO_MAIN = ('#include <fmt/core.h>\n#include <nlohmann/json.hpp>\n\n'
            'int main() { fmt::print("{}\\n", nlohmann::json{{"libraries", 2}}.dump()); }\n')


def home():
    return Path(os.environ["USERPROFILE"])


def another_drive():
    """D:, or a drive made in a file where the machine has none."""
    if Path("D:/").exists():
        return Path("D:/")
    script = SHARED / "disk.txt"
    script.write_text("create vdisk file=C:\\first-hour\\disk.vhdx maximum=8192 type=expandable\nattach vdisk\n"
                      "create partition primary\nformat fs=ntfs quick\nassign letter=M\n", encoding="ascii")
    subprocess.run(["diskpart", "/s", str(script)], check=True, stdout=subprocess.DEVNULL)
    return Path("M:/")


def install(report):
    s = Session(report, "01 install", "PowerShell", home(), MUD_DOWNLOAD_URL=SERVER)
    shown = s.run(f"irm {SERVER}/install.ps1 | iex", has=["installed mud"])
    told = re.search(r"^ +(\[Environment\]::SetEnvironmentVariable.*)$", shown.text, re.M)
    if told:
        s.run(told[1])
    else:
        s.problem("install.ps1", "no line that puts mud on PATH")
    s.note("a new window")
    s.env = new_window()
    s.run("mud --version", has=["x86_64-pc-windows-msvc"])
    s.run("mud", has=["Usage"])
    s.run("mud doctor", has=["Visual Studio"])
    s.note("the script again")
    s.env["MUD_DOWNLOAD_URL"] = SERVER
    s.run(f"irm {SERVER}/install.ps1 | iex", has=["in place of"], lacks=["is not on your PATH"])
