#!/usr/bin/env python3
"""The first hour of a new user on Windows, played on a machine of the CI and written down.

    python tests/first_hour/sessions.py --dist <folder of the archive> --out <folder> <part>...

Each command is typed into a new console window of the shell it is for, and the transcript holds
what that window showed, with the exit code and the time. A command that ends otherwise than it
should, or shows what nobody should see (NEVER, below), is a problem; with one the run fails.

It changes the machine (users, the registry, Visual Studio's list of installs): for a machine that is thrown
away, never for one's own."""

import argparse
import base64
import contextlib
import ctypes
import json
import os
import re
import secrets
import shutil
import subprocess
import sys
import threading
import time
import traceback
import winreg
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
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
        for what, pattern in NEVER.items():
            found = pattern.search(shown.text)
            if found:
                self.problem(line, f"{what}: {shown.text[max(0, found.start() - 30):found.end() + 30]!r}")
        for text in shown.text.splitlines():
            if MIXED.search(text) and "/showIncludes" not in text:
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


# ---------------------------------------------------------------- the parts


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


def first_project(report, number, shell, folder, name):
    """A new project, a library, two, a test, a release build, and each of them again."""
    s = Session(report, f"{number} first project, {shell}", shell, folder)
    s.run(f"mud new {name}")
    s.cd(name)
    s.run("mud run", has=[f"Hello from {name}!"])
    s.run("mud add fmt", has=["Adding fmt"])
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("mud add fmt nlohmann-json", has=["Adding nlohmann-json", "Keeping fmt"])
    s.write("src/main.cpp", TWO_MAIN)
    s.write("tests/adds.cpp", "int main() { return 1 + 1 == 2 ? 0 : 1; }\n")
    s.run("mud test", has=["100% tests passed"])
    s.run("mud test", has=["100% tests passed"], lacks=["Building", "Configuring"])
    s.run("mud build --release", has=["Finished release"])
    s.run("mud build --release", has=["Finished release"], lacks=["Building", "Configuring"])
    s.run("mud status")
    return s


def start(report):
    install(report)
    first_project(report, "02", "PowerShell", home() / "first", "hello")
    for number, shell in (("03", "cmd.exe"), ("04", "Git Bash"), ("05", "Developer PowerShell")):
        s = Session(report, f"{number} {shell}", shell, home() / shell.replace(" ", "-").lower())
        s.run("mud doctor", has=["Visual Studio"])
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
        s.run("mud run -- a b", has=["hello from fmt"])
        s.run("mud test", code="any")
        s.write("src/main.cpp", "int main() { return missing; }\n")
        s.run("mud build", code=1, has=["missing"])
        s.run("mud clean")


def documents(report):
    for number, page in (("10", "README.md"), ("11", "docs/getting-started.md"), ("12", "docs/compilers.md")):
        s = Session(report, f"{number} {Path(page).name}", "PowerShell", home() / "docs" / Path(page).stem)
        if page == "docs/compilers.md":  # which is about a project that is there
            s.run("mud new any")
            s.cd("any")
        follow(s, (REPO / page).read_text(encoding="utf-8"))
    troubleshooting(report)
    older_toolset(report)


def follow(s, text):
    """Runs what a page shows for Windows: the lines after `$` in its transcripts, and its blocks
    for PowerShell; and writes the files it shows under their names."""
    file = None
    for block in re.finditer(r"^```([\w-]*)\n(.*?)^```$|`([\w./-]+\.[ch]pp)`:$|^## Build `mud` from source$",
                             text, re.M | re.S):
        language, body = block[1], block[2]
        if block[0].startswith("## Build"):
            return
        if language is None:
            file = block[3]
        elif language == "cpp" and file:
            s.write(file, body)
            file = None
        elif language == "powershell":
            if "install.ps1" in body:
                s.env["MUD_DOWNLOAD_URL"] = SERVER
                body = body.replace(RAW, SERVER)
            elif body.startswith("scoop "):  # is not here, and has the released mud, not this one
                s.note(f"not run: {body.strip()}")
                continue
            elif "MSVC" in body:
                continue  # a path of one machine: older_toolset() below
            shown = s.run(body.strip(), code="any" if "clang-cl" in body else 0)
            # The CI's Clang may be older than its Visual Studio takes: a limit that the page names.
            if shown.code != 0 and "STL1000" not in shown.text and "clang-cl" in body:
                s.problem(body.strip(), f"exit {shown.code}")
        elif language == "mud":
            for line in re.findall(r"^\$ (.*)$", body, re.M):
                if line.startswith("cd "):
                    s.cd(line[3:])
                else:
                    s.run(line)


def troubleshooting(report):
    """The faults docs/troubleshooting.md starts from, and what it says to do about them."""
    s = Session(report, "13 troubleshooting.md", "PowerShell", home() / "docs" / "troubleshooting")
    s.run("mud build", code=2, has=["no mud.toml found"])
    s.run("mud new hello")
    s.run("mud -C hello build")
    s.cd("hello")
    s.run("mud add png", code=2, has=["libpng"])
    s.run("mud search png", has=["libpng"])
    s.run("mud add fmt --git https://github.com/fmtlib/fmt --tag 99.9", code="any", has=["not found"])
    s.run("git init -q; git add --force .mud; mud build", code="any")
    s.run("git rm -r -q --cached .mud; mud build")
    s.write("src/bin/other.cpp", "int main() {}\n")
    s.run("mud run", code="any", has=["--bin"])
    s.run("mud run --bin other")
    s.write("src/main.cpp", "#include <fmt/format.h>\nint main() {}\n")
    s.run("mud build", code=1, has=["mud add fmt"])
    s.run("mud build -v", code=1)
    s.run("mud clean")
    s.run("mud help platforms")


def older_toolset(report):
    tools = sorted(Path(studio(), "VC/Tools/MSVC").iterdir(), key=lambda path: path.name)
    s = Session(report, "14 another compiler", "PowerShell", home() / "toolset")
    s.note("the toolsets of this Visual Studio: " + ", ".join(path.name for path in tools))
    cl = str(tools[0] / "bin/Hostx64/x64/cl.exe").replace("/", "\\")
    s.run("mud new older")
    s.cd("older")
    s.run(f"$env:CC = '{cl}'; $env:CXX = $env:CC; mud doctor", has=[tools[0].name])
    s.run(f"$env:CC = '{cl}'; $env:CXX = $env:CC; mud run", has=["Hello from older!"])
    s.run("$env:CXX = 'cl'; mud build", code="any")
    s.shell = "cmd.exe"
    s.run("set CXX=g++&& mud build", code="any")
    s.run(f"set CC={cl}&& set CXX={cl}&& mud build")


# As the user whose name has a space and letters outside ASCII, who is no administrator.


def stranger(report):
    install(report)
    s = first_project(report, "20", "PowerShell", home() / "Meine Projekte é", "hello")
    s.run("mud tree")
    s.run("mud clean")

    s = Session(report, "21 a folder with spaces", "cmd.exe", home() / "Documents" / "My Gâme (new)")
    s.run("mud init", code="any")
    s.run("mud init --name my-game")
    s.run("mud run")
    s.write("src/main.cpp", "#include <nothing.h>\nint main() {}\n")
    s.run("mud build", code=1, has=["nothing.h", "Gâme"])
    s.run("mud build -v", code=1, has=["nothing.h"])
    s.write("mud.toml", (s.cwd / "mud.toml").read_text(encoding="utf-8") + "nope = 1\n")
    s.run("mud build", code=2, has=["nope"])

    for length, code, has in ((120, 0, ["hello from fmt"]), (150, "any", []), (180, "any", []), (205, 1, ["characters"])):
        deep = home() / "deep"
        while len(str(deep)) < length - 5:
            deep /= "a-folder-with-a-long-name"[:length - 6 - len(str(deep))]
        s = Session(report, f"22 a path of {length} characters", "PowerShell", deep)
        s.run("mud new deep")
        s.cd("deep")
        s.note(f"the project's path has {len(str(s.cwd))} characters")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", code=code, has=has)

    other = Path("D:/first-hour-d")
    if Path("D:/").exists():
        s = Session(report, "23 another drive", "PowerShell", other / "work")
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s = Session(report, "24 a junction", "cmd.exe", home() / "linked")
        s.run(f'mklink /J work "{other / "work"}"')
        s.cd("work/hello")
        s.run("mud run", has=["hello from fmt"])
        s.run("mud build --release")
        s.run("mud clean")

    for setting in ("true", "false"):
        # With `true` the libraries are fetched again, as that setting would have git write them.
        fresh = {"MUD_HOME": str(home() / "home-true")} if setting == "true" else {}
        s = Session(report, f"25 core.autocrlf {setting}", "PowerShell", home() / f"autocrlf-{setting}", **fresh)
        s.run(f"git config --global core.autocrlf {setting}")
        s.run("git config --global user.name 'José Núñez'; git config --global user.email jose@example.com")
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt zlib")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s.run("git init -q; git add --all; git commit -q -m First")
        s.cd("..")
        s.run("git clone -q hello copy")
        s.cd("copy")
        s.run("mud run", has=["hello from fmt"], lacks=["Fetching"])
        s.run("mud update")
        s.run("git status --short", lacks=["mud.lock", "mud.toml"])
        s.run("mud remove zlib")
        s.run("git diff --stat")


def existing(report):
    vcpkg = os.environ.get("VCPKG_INSTALLATION_ROOT", "C:\\vcpkg")
    for number, name, shell, said, variables in (
            ("30", "vcpkg", "PowerShell", "packed with zlib", {"VCPKG_ROOT": vcpkg}),
            ("31", "fetched", "cmd.exe", "fetched with", {})):
        project = home() / "existing" / name
        shutil.copytree(HERE / "fixtures" / name, project)
        s = Session(report, f"{number} an existing project, {name}", shell, project, **variables)
        s.run("mud build")
        s.run("mud build", lacks=["Building", "Configuring"])
        s.run("mud run", has=[said])
        s.run("mud status")
        s.run("mud add zlib")
        s.run("mud run", has=[f"{name if name != 'vcpkg' else 'packed'} with zlib"])
        s.run("mud status", has=["mud store"])
        s.run("mud remove zlib")
        s.run("mud run", has=[said])
        s.run("dir")


def faults(report):
    install(report)
    work = home() / "faults"
    s = Session(report, "40 a refused network", "PowerShell", work / "network", HTTPS_PROXY="http://127.0.0.1:9",
                HTTP_PROXY="http://127.0.0.1:9", MUD_HOME=str(work / "home-network"))
    s.run("mud doctor", code="any")
    s.run("mud new offline")
    s.cd("offline")
    s.run("mud add fmt", code="any")
    s.run("mud build", code=1, has=["HTTPS_PROXY"])

    s = Session(report, "41 files in use", "PowerShell", work / "used")
    s.run("mud new busy")
    s.cd("busy")
    s.write("src/main.cpp", '#include <iostream>\n\nint main() { std::cout << "running" << std::endl; std::cin.get(); }\n')
    s.run("mud build")
    program = s.cwd / ".mud/build/dev/bin/busy.exe"
    s.note("the program still runs in another window")
    running = subprocess.Popen([str(program)], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
    running.stdout.readline()
    s.write("src/main.cpp", "int main() { return 0; }\n")
    s.run("mud build", code=1, has=["LNK1168", "is in use"], lacks=["link.exe"])
    s.run("mud clean", code=1, has=["busy.exe", "a program has it open"])
    running.kill()
    running.wait()
    s.note("it has ended")
    s.run("mud build", lacks=["CMake Error"])
    s.note("an editor holds a file of the build folder")
    with held(s.cwd / ".mud/build/dev/build.ninja"):
        s.run("mud clean", code=1, has=["build.ninja"])
    s.run("mud build", lacks=["CMake Error"])
    s.run("mud clean")

    fresh = work / "home-scanned"
    fresh.mkdir(parents=True)
    s = Session(report, "42 a virus scanner", "PowerShell", work / "scanned", MUD_HOME=str(fresh))
    s.run("mud new scanned")
    s.cd("scanned")
    with scanner(fresh):
        s.run("mud add fmt zlib nlohmann-json")
        s.run("mud build")

    s = Session(report, "43 Ctrl-C", "cmd.exe", work / "stopped", MUD_HOME=str(work / "home-stopped"))
    s.run("mud new stopped")
    s.cd("stopped")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud build", code=None, interrupt_at=str(work / "home-stopped/build/*/**/*.obj"), lacks=["error:"])
    s.run("mud run", has=["hello from fmt"])

    ninja = next(Path(s.env["MUD_HOME"]).glob("tools/ninja-*/ninja.exe"))
    for target in ("sleeps", "compiles"):
        s.cwd = work / "stopped" / target
        shutil.copytree(HERE / "fixtures/slow", s.cwd)
        with open(s.cwd / "long.cpp", "w", encoding="utf-8") as out:
            out.writelines(f"int f{i}(int a) {{ return a * {i} + 1; }}\n" for i in range(400_000))
        s.env["SLOW"] = target
        started = s.cwd / f".mud/build/dev/{target}.started"
        s.note(f"Ctrl-C while a step {target}")
        s.run("mud build", code=None, interrupt_at=str(started), lacks=["error:"], slow=25)
        started.unlink(missing_ok=True)
        s.note("the same with Ninja alone")
        s.run(f'cd .mud\\build\\dev && "{ninja}" {target}', code="any", interrupt_at=str(started), slow=600)

    both = str(work / "home-both")
    sessions = []
    for name in ("one", "two"):
        s = Session(report, f"44 two at once, {name}", "PowerShell", work / "both", MUD_HOME=both)
        s.run(f"mud new {name}")
        s.cd(name)
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        sessions.append(s)
    screens = [(s, s.begin("mud run")) for s in sessions]
    for s, screen in screens:
        s.end("mud run", screen, has=["hello from fmt"])

    s = Session(report, "45 a library that does not compile", "PowerShell", work / "broken")
    shutil.copytree(HERE / "fixtures/broken", s.cwd / "broken")
    s.run("mud new uses-broken")
    s.cd("uses-broken")
    s.run("mud add broken --path ../broken", code="any")
    s.run("mud build", code=1, has=["missing"])


@contextlib.contextmanager
def paths_made(root):
    """The names, from `root` on, of all files and folders made below it, those deleted at once too."""
    kernel = windows_screen._kernel()
    share_all, open_existing, a_folder = 7, 3, 0x02000000
    handle = kernel.CreateFileW(str(root), 1, share_all, None, open_existing, a_folder, None)
    if handle in (None, ctypes.c_void_p(-1).value):
        raise ctypes.WinError(ctypes.get_last_error())
    names = set()
    last = "the-last-one"

    def listen():
        buffer = ctypes.create_string_buffer(1 << 20)
        size = ctypes.c_uint32()
        while last not in names:
            files_and_folders = 1 | 2
            if not kernel.ReadDirectoryChangesW(ctypes.c_void_p(handle), buffer, len(buffer), True,
                                                files_and_folders, ctypes.byref(size), None, None):
                return
            told, at = buffer[:size.value], 0
            while told:
                step, _, length = (int.from_bytes(told[at + i:at + i + 4], "little") for i in (0, 4, 8))
                names.add(told[at + 12:at + 12 + length].decode("utf-16-le"))
                if step == 0:
                    break
                at += step

    listener = threading.Thread(target=listen, daemon=True)
    listener.start()
    try:
        yield names
    finally:
        (root / last).touch()
        listener.join(20)
        names.discard(last)
        kernel.CloseHandle(ctypes.c_void_p(handle))


def paths(report):
    """The longest path that a project with two libraries can have, and what is longest below it."""
    if not (home() / ".local/bin/mud.exe").exists():
        install(report)

    def works(length):
        above = home() / "paths"
        above /= "a" * (length - len(str(above / "x" / "deep")) + 1)
        s = Session(report, f"60 a path of {length} characters", "PowerShell", above, MUD_INDEX="builtin")
        s.run("mud new deep")
        s.cd("deep")
        s.note(f"the project's path has {len(str(s.cwd))} characters")
        s.run("mud add fmt nlohmann-json")
        s.write("src/main.cpp", TWO_MAIN)
        with paths_made(s.cwd) as names:
            shown = s.run("mud run", code="any")
        s.note("the longest paths in the project, by the characters after the project's own")
        for name in sorted(names, key=len, reverse=True)[:12]:
            s.say(f"{len(name) + 1:5} {name}")
        return shown.code == 0

    longest, too_long = PROJECT_PATH, 200
    s = Session(report, "61 the longest path", "PowerShell", home())
    if not works(longest):
        s.problem("mud run", f"does not work in a path of {longest} characters")
        longest = 100
    while too_long - longest > 1:
        middle = (longest + too_long) // 2
        if works(middle):
            longest = middle
        else:
            too_long = middle
    s.note(f"a project's path can have {longest} characters")


# The machine without its Visual Studio, and then with what mud's advice installs.


def tools(report):
    install(report)
    instances = Path("C:/ProgramData/Microsoft/VisualStudio/Packages/_Instances")
    aside = SHARED / "instances"
    s = Session(report, "50 no C++ tools", "PowerShell", home() / "none")
    s.note(f"installs before: {vswhere('-all', '-products', '*', '-property', 'displayName')}")
    shutil.move(instances, aside)
    s.note("Visual Studio's installer is there, and no Visual Studio")
    s.run("mud new hello")
    s.cd("hello")
    s.run("mud build", code=1, has=["winget"], lacks=["Downloading"])
    s.run("mud doctor", code=1, has=["winget"])
    installer = Path("C:/Program Files (x86)/Microsoft Visual Studio/Installer")
    installer.rename(installer.with_name("Installer-aside"))
    s.note("nor its installer: a new machine")
    said = s.run("mud build", code=1, has=["winget"])
    s.run("mud doctor", code=1, has=["winget"])
    installer.with_name("Installer-aside").rename(installer)

    s.note("what the message says to run")
    s.env["PATH"] += ";" + os.path.expandvars("%LOCALAPPDATA%\\Microsoft\\WindowsApps")
    s.run("Get-Command winget | Format-List Source, Version", code="any")
    told = re.search(r"`(winget install [^`]*)`", said.text)
    if told and shutil.which("winget"):
        s.run(told[1] + " --accept-source-agreements --accept-package-agreements", timeout=1500, slow=600)
    else:
        s.note("there is no winget here: the installer of the Build Tools itself, with the same arguments")
    if not vswhere("-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                   "-property", "installationPath"):
        s.run("curl.exe -fsSLo vs.exe https://aka.ms/vs/17/release/vs_BuildTools.exe; "
              "Start-Process -Wait .\\vs.exe '--quiet --wait --norestart --nocache "
              "--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended'", timeout=1500, slow=600)
    s.run("mud doctor", has=["BuildTools"])
    s.run("mud run", has=["Hello from hello!"])
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud run", has=["hello from fmt"])


# ---------------------------------------------------------------- a project that grows


REPORT_HPP = """#pragma once
#include <string>

std::string report(const std::string& city);
"""
REPORT_CPP = """#include <weather/report.hpp>

#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <zlib.h>

std::string report(const std::string& city) {
  sqlite3* store = nullptr;
  sqlite3_open(":memory:", &store);
  sqlite3_close(store);
  nlohmann::json told;
  told["city"] = city;
  told["check"] = crc32(0, reinterpret_cast<const Bytef*>(city.data()), static_cast<uInt>(city.size()));
  told["sqlite"] = sqlite3_libversion();
  return told.dump();
}
"""
WEATHER_MAIN = """#include <GLFW/glfw3.h>
#include <spdlog/spdlog.h>
#include <weather/report.hpp>

int main(int argc, char** argv) {
  spdlog::info("window library {}", glfwGetVersionString());
  spdlog::info("{}", report(argc > 1 ? argv[1] : "Pune"));
}
"""
WEATHER_TEST = """#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <weather/report.hpp>

TEST_CASE("the city is in the report") { CHECK(report("Pune").find("Pune") != std::string::npos); }
"""


def another_drive():
    """D:, or a drive made in a file where the machine has none."""
    if Path("D:/").exists():
        return Path("D:/")
    script = SHARED / "disk.txt"
    script.write_text("create vdisk file=C:\\first-hour\\disk.vhdx maximum=8192 type=expandable\nattach vdisk\n"
                      "create partition primary\nformat fs=ntfs quick\nassign letter=M\n", encoding="ascii")
    subprocess.run(["diskpart", "/s", str(script)], check=True, stdout=subprocess.DEVNULL)
    return Path("M:/")


def in_every_shell(s, line, **expected):
    """`line` in each shell that a machine with Visual Studio has, and as Visual Studio Code opens one."""
    before = s.shell, s.env
    for shell in ("cmd.exe", "PowerShell", "PowerShell 7", "Git Bash", "Developer Command Prompt",
                  "Developer PowerShell"):
        s.shell = shell
        s.note(shell)
        s.run(line, **expected)
    code = "C:\\Users\\runneradmin\\AppData\\Local\\Programs\\Microsoft VS Code"
    s.shell = "PowerShell 7"
    s.env = {**s.env, "TERM_PROGRAM": "vscode", "TERM_PROGRAM_VERSION": "1.107.1", "COLORTERM": "truecolor",
             "LANG": "en_US.UTF-8", "VSCODE_INJECTION": "1", "VSCODE_GIT_IPC_HANDLE": "\\\\.\\pipe\\vscode-git-1.sock",
             "GIT_ASKPASS": f"{code}\\resources\\app\\extensions\\git\\dist\\askpass.sh",
             "VSCODE_GIT_ASKPASS_NODE": f"{code}\\Code.exe", "VSCODE_GIT_ASKPASS_EXTRA_ARGS": "",
             "VSCODE_GIT_ASKPASS_MAIN": f"{code}\\resources\\app\\extensions\\git\\dist\\askpass-main.js"}
    s.note("the terminal of Visual Studio Code")
    s.run(line, **expected)
    s.shell, s.env = before


def grow(report):
    install(report)
    s = Session(report, "70 a project that grows", "PowerShell", home() / "source" / "repos")
    s.run("mud --help")
    s.run("mud new Weather", code="any")
    s.run("mud new weather")
    s.cd("weather")
    s.run("mud run", has=["Hello from weather!"])
    s.note("what a newcomer tries")
    for line in ("mud list", "mud install fmt", "mud ls", "mud add json", "mud add sqlite", "mud add gtest", "mud build --debug",
                 "mud run hello", "mud help add", "mud add"):
        s.run(line, code="any")
    s.run("mud search json")
    s.run("mud info glfw")
    s.run("mud add nlohmann-json")
    s.run("mud add zlib sqlite3")
    s.run("mud add spdlog glfw")
    s.write("include/weather/report.hpp", REPORT_HPP)
    s.write("src/report.cpp", REPORT_CPP)
    s.write("src/main.cpp", WEATHER_MAIN)
    s.run("mud run -- Oslo", has=["window library", "Oslo"])
    s.run("mud status")
    s.run("mud tree")
    s.run("mud tree --why fmt")
    s.note("tests")
    s.write("tests/report.cpp", WEATHER_TEST)
    s.run("mud test", code="any")
    s.run("mud add doctest --dev")
    s.run("mud test", has=["100% tests passed"])
    s.write("tests/wrong.cpp", '#include <cassert>\n#include <iostream>\n\nint main() {\n'
            '  std::cout << "before the check" << std::endl;\n  assert(1 + 1 == 3);\n}\n')
    s.run("mud test", code=1, timeout=120, has=["1 + 1 == 3", "1 tests failed out of 2"])
    s.run("mud test report", has=["100% tests passed"])
    s.run("mud test nothing", code="any")
    s.run("Remove-Item tests/wrong.cpp; mud test", has=["100% tests passed"])
    s.note("a second program")
    s.write("src/bin/weather-import.cpp",
            '#include <weather/report.hpp>\n#include <iostream>\n\nint main() { std::cout << "imported " << report("Rome") << "\\n"; }\n')
    s.run("mud run", code="any")
    s.run("mud run --bin weather-import", has=["imported"])
    s.run("mud run --bin weather -- Lima", has=["Lima"])
    s.note("a program that crashes, one that ends with a code, and one that prints a letter outside ASCII")
    s.write("src/bin/crash.cpp", "int main(int argc, char**) { int* p = argc > 99 ? &argc : nullptr; *p = 1; }\n")
    s.run("mud run --bin crash", code=None, has=["`crash.exe` crashed: access violation"])
    s.run("mud run --release --bin crash", code=None, has=["crashed"])
    s.write("src/bin/crash.cpp", "int main() { return 3; }\n")
    s.run("mud run --bin crash", code=3)
    s.run("Remove-Item src/bin/crash.cpp; mud build")

    s.note("a library of its own")
    s.cd("..")
    s.run("mud new units --lib")
    s.cd("units")
    s.run("mud test", has=["100% tests passed"])
    s.run("mud run", code="any")
    s.cd("../weather")
    s.run("mud add units --path ../units")
    s.write("src/bin/weather-import.cpp", '#include <units/units.hpp>\n#include <iostream>\n\n'
            'int main() { std::cout << "sum " << units::add(2, 3) << "\\n"; }\n')
    s.run("mud run --bin weather-import", has=["sum 5"])
    (s.cwd / "../units/src/units.cpp").write_text(
        '#include "units/units.hpp"\n\nnamespace units {\n\nint add(int a, int b) { return 10 * (a + b); }\n\n}\n')
    s.note("units.cpp is changed: the sum is ten times itself")
    s.run("mud run --bin weather-import", has=["sum 50"])

    s.note("release, update, remove")
    s.run("mud build --release", has=["Finished release"])
    s.run(".mud\\build\\release\\bin\\weather.exe Cairo", has=["Cairo"])
    s.run("mud run --release --bin weather -- Quito", has=["Quito"], lacks=["Building"])
    s.run("mud update")
    s.run("mud build")
    s.run("mud remove nlohmann-json")
    s.run("mud build", code=1, has=["mud add nlohmann-json"])
    s.write("src/report.cpp", REPORT_CPP.replace("#include <nlohmann/json.hpp>\n", "").replace("nlohmann::json told", "std::string told")
            .replace('told["city"] = city;', "told += city;").replace('told["check"] = ', "told += ' '; told += std::to_string(")
            .replace("city.size()));", "city.size())));").replace('told["sqlite"] = ', "told += ").replace("told.dump()", "told"))
    s.run("mud run --bin weather -- Bern", has=["Bern"])
    s.run("mud test", has=["100% tests passed"])
    s.run("mud remove nlohmann-json", code="any")

    s.note("another name for the folder")
    s.cd("..")
    s.run("Rename-Item weather forecast")
    s.cd("forecast")
    s.run("mud run --bin weather -- Bern", has=["Bern"])
    s.run("mud run --bin weather -- Bern", has=["Bern"], lacks=["Building", "Configuring"])
    s.run("Get-ChildItem -Force -Name")

    s.note("another drive, first without the library beside it")
    target = another_drive() / "work"
    target.mkdir(exist_ok=True)
    s.cd("..")
    s.run(f"Move-Item forecast {str(target)}")
    s.cwd = target / "forecast"
    s.run("mud build", code="any")
    s.run(f"Move-Item {home()}\\source\\repos\\units {str(target)}")
    s.run("mud run --bin weather -- Bern", has=["Bern"])
    s.run("mud test", has=["100% tests passed"])
    s.run("Get-ChildItem -Force -Name")
    in_every_shell(s, "mud run --bin weather -- Bern", has=["Bern"], lacks=["Building", "Configuring"])
    s.note("an edit in each shell")
    for shell in ("Developer Command Prompt", "Git Bash", "PowerShell 7"):
        s.shell = shell
        s.write("src/bin/weather-import.cpp", f'#include <iostream>\n\nint main() {{ std::cout << "from {shell}\\n"; }}\n')
        s.run("mud run --bin weather-import", has=[f"from {shell}"], lacks=["Configuring"])
    s.note("a fresh build in the prompt whose compiler is for x86")
    s.shell = "Developer Command Prompt"
    s.run("mud clean")
    s.run("mud run --bin weather -- Bern", has=["Bern"], lacks=["Building zlib"])
    s.run("mud doctor")


def web(report):
    """A library with others below it, one of which needs a program that Windows does not bring."""
    install(report)
    s = Session(report, "71 curl", "PowerShell", home() / "web")
    s.run("mud new fetch")
    s.cd("fetch")
    s.run("mud add curl")
    s.write("src/main.cpp", '#include <curl/curl.h>\n#include <iostream>\n\nint main() { std::cout << curl_version() << "\\n"; }\n')
    s.run("mud run", code="any", timeout=1500, slow=1200)
    s.run("mud doctor", code="any")
    s.note("a new window, once Strawberry Perl is installed: it puts these on PATH")
    s.env["PATH"] += ";C:\\Strawberry\\c\\bin;C:\\Strawberry\\perl\\site\\bin;C:\\Strawberry\\perl\\bin"
    s.run("mud run", has=["libcurl"], timeout=1500, slow=1200)
    s.run("mud tree")
    s.note("as docs/cross-platform.md writes it")
    s.env = new_window()
    s.write("mud.toml", """[package]
name = "fetch"
version = "0.1.0"
cpp = 20

[dependencies.curl]
version = "8"
options = { CURL_USE_LIBPSL = false }

[dependencies.curl.windows]
options = { CURL_USE_OPENSSL = false, CURL_USE_SCHANNEL = true }
""")
    s.run("mud run", has=["Schannel"], timeout=900, slow=600)


# ---------------------------------------------------------------- projects of others


def theirs(report, number, repository, commit, library, toolchain, program):
    """Somebody's project as it is, then with one library from the store, then as it was."""
    s = Session(report, f"{number} {repository.split('/')[1]}", "PowerShell", home() / "source" / "repos")
    s.run(f"git clone -q https://github.com/{repository}", timeout=900, slow=600)
    s.cd(repository.split("/")[1])
    s.run(f"git checkout -q {commit}")
    if toolchain:
        s.env["VCPKG_ROOT"] = "C:\\vcpkg"
    first = s.run("mud build", code="any", timeout=2100, slow=2000)
    advised = re.search(r"take it from the index: (mud add [\w-]+)", first.text)
    if advised:  # the machine lacks a library, and CMake alone stops there too
        s.run(advised[1])
        first = s.run("mud build", timeout=2100, slow=2000)
    if first.code != 0:
        s.note("the same with CMake alone")
        cmake = next(Path(os.environ["LOCALAPPDATA"], "mud/tools").glob("cmake-*/**/bin/cmake.exe"))
        ninja = next(Path(os.environ["LOCALAPPDATA"], "mud/tools").glob("ninja-*/ninja.exe"))
        given = '-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake ' if toolchain else ""
        s.shell = "cmd.exe"
        s.run(f'call "{studio()}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul && "{cmake}" -S . -B ..\\plain -G Ninja '
              f'-DCMAKE_MAKE_PROGRAM="{ninja}" -DCMAKE_BUILD_TYPE=Debug {given}&& "{cmake}" --build ..\\plain',
              code="any", timeout=2100, slow=2000)
        s.shell = "PowerShell"
    if toolchain:
        s.run("mud init", code="any", timeout=1500, slow=1500)
        s.run("Get-Content mud.toml", code="any")
        s.run("mud build", timeout=2100, slow=2000)
    s.run("mud build", lacks=["Building", "Configuring"])
    s.run("mud status")
    s.run(program, code="any")
    s.run("mud test", code="any", timeout=600, slow=600)
    s.run(f"mud add {library}")
    s.run("Get-Content mud.toml")
    s.run("mud build", timeout=2100, slow=2000)
    s.run("mud status", has=["mud store"])
    s.run(program, code="any")
    s.run(f"mud remove {library}")
    s.run("mud build", timeout=2100, slow=2000)
    s.run("mud status", lacks=["mud store"])
    s.run("git status --short")


def fetching(report):
    install(report)
    theirs(report, "72", "microsoft/vcpkg-tool", "934248dd4c69d58e0ed34fe32f8c2524a9423c03", "fmt", False,
           "mud run --bin vcpkg -- version")


def manifests(report):
    install(report)
    subprocess.run(["git", "-C", "C:/vcpkg", "pull", "-q"], check=False)
    subprocess.run(["C:/vcpkg/bootstrap-vcpkg.bat", "-disableMetrics"], check=False)
    theirs(report, "73", "microsoft/cppgraphqlgen", "7df6c3f5dd97e4601335ab589b8ea656ea756abd", "pegtl", True,
           "mud run --bin schemagen -- --version")


# ---------------------------------------------------------------- what goes wrong


def odd(report):
    install(report)
    top = home() / "odd"
    for number, (folder, shell) in enumerate((
            ("C++ projects", "PowerShell"), ("R&D 100% done", "cmd.exe"), ("it's (mine) #1", "PowerShell"),
            ("Проекты 日本語", "PowerShell"), ("[work] $HOME", "cmd.exe"), ("a, b=c", "PowerShell"),
            ("bang! ^caret @at", "cmd.exe"))):
        s = Session(report, f"74 a folder's name {number}", shell, top / folder)
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.write("src/more.cpp", "int more() { return 1; }\n")
        s.write("tests/adds.cpp", "int more();\n\nint main() { return more() - 1; }\n")
        s.run("mud run", has=["hello from fmt"])
        s.run("mud test", has=["100% tests passed"])
        s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])

    s = Session(report, "75 a folder that CMake cannot have", "PowerShell", top / "a;b")
    s.run("mud new hello")
    s.cd("hello")
    s.run("mud build", code=1, has=["has a `;`"], lacks=["CMake Error"])
    s = Session(report, "75 mud init in a folder", "PowerShell", top / "C++ Projects 2" / "My App")
    s.run("mud init", code="any")

    cloud = home() / "OneDrive - Contoso GmbH" / "Documents"
    s = Session(report, "76 subst and OneDrive", "cmd.exe", cloud)
    s.run("mud new cloud")
    s.cd("cloud")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.write("include/cloud/a.hpp", "#pragma once\ninline int a() { return 1; }\n")
    s.write("tests/a.cpp", "#include <cloud/a.hpp>\n\nint main() { return a() - 1; }\n")
    s.run("mud test", has=["100% tests passed"])
    s.run(f'subst X: "{cloud}"')
    s.cwd = Path("X:/cloud")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.note("the header is changed: the test has to fail")
    s.write("include/cloud/a.hpp", "#pragma once\ninline int a() { return 2; }\n")
    s.run("mud test", code=1, has=["0% tests passed"])
    s.run("mud clean")
    s.run("mud build")
    s.write("include/cloud/a.hpp", "#pragma once\ninline int a() { return 1; }\n")
    s.run("mud test", has=["100% tests passed"])
    s.run("dir /a /b")
    s.cwd = cloud / "cloud"
    s.run("mud run", has=["hello from fmt"])
    s.run("dir /a /b")
    s.note("a link to the folder, as OneDrive's own is one, and files that are read-only")
    s.cwd = home()
    s.run(f'mklink /D cloud-link "{cloud}"')
    s.cwd = home() / "cloud-link" / "cloud"
    s.run("attrib +R /S *.*")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud add zlib", code="any")
    s.run("attrib -R /S *.*")
    s.run("mud add zlib")
    s.run("mud test", has=["100% tests passed"])
    s.run("mud clean")
    s.run("subst X: /D")

    s = Session(report, "77 a file held open", "PowerShell", top / "held")
    s.run("mud new held")
    s.cd("held")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.write("src/part.cpp", "int part() { return 0; }\n")
    s.run("mud build")
    inside = s.cwd / ".mud/build/dev"
    held_files = [s.cwd / "compile_commands.json", s.cwd / "mud.lock", *inside.glob(".ninja_*"), inside / "CMakeCache.txt",
                  inside / "build.ninja", inside / "bin/held.exe", *inside.glob("**/part.cpp.obj"), *inside.glob("**/held.lib"),
                  *(s.cwd / ".mud").glob("*.*"), s.cwd / ".mud/lock"]
    for turn, path in enumerate(path for path in dict.fromkeys(held_files) if path.is_file()):
        s.note(f"{path.relative_to(s.cwd)} is held")
        s.write("src/part.cpp", f"int part() {{ return {turn + 1}; }}\nint more_{turn}() {{ return 0; }}\n")
        s.write("src/main.cpp", FMT_MAIN + f"// {turn}\n")
        library = ("zlib", "doctest", "cli11")[turn % 3]
        with held(path):
            s.run("mud build", code="any", timeout=60)
            s.run(f"mud add {library}", code="any", timeout=60)
            s.run("mud build", code="any", timeout=60)
        s.note("it is free")
        s.run("mud run", has=["hello from fmt"])
        s.run(f"mud remove {library}", code="any")
    s.note("another terminal is in the build folder")
    other = subprocess.Popen(["cmd.exe", "/k"], cwd=inside / "bin", stdin=subprocess.PIPE, stdout=subprocess.DEVNULL)
    s.run("mud clean", code="any")
    other.kill()
    other.wait()
    s.run("mud run", has=["hello from fmt"])

    store = Path(os.environ["LOCALAPPDATA"], "mud")
    who = os.environ["USERNAME"]
    s = Session(report, "78 no rights to the store", "PowerShell", top / "rights")
    s.run("mud new rights")
    s.cd("rights")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.shell = "cmd.exe"
    s.note(f"{who} may read {store} and not write there")
    s.run(f'icacls "{store}" /inheritance:r /grant:r "{who}:(OI)(CI)(RX)" /q')
    for line, code in (("mud doctor", 1), ("mud build", "any"), ("mud add zlib", "any"), ("mud status", 0),
                       ("mud search zlib", 0), ("mud build --release", 1)):
        s.run(line, code=code, timeout=120)
    s.note("what the message advises: another folder")
    s.run("set MUD_HOME=C:\\mud&& mud run", has=["hello from fmt"])
    s.run(f'icacls "{store}" /reset /q')
    s.run("mud run", has=["hello from fmt"])

    s = Session(report, "79 one project in two terminals", "PowerShell", top / "both")
    s.run("mud new both")
    s.cd("both")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    for part in range(12):
        s.write(f"src/part{part}.cpp", f"#include <iostream>\n#include <regex>\n\nbool part{part}() "
                f'{{ return std::regex_match("{part}", std::regex("[0-9]+")); }}\n')
    for first, second in (("mud run", "mud run"), ("mud build", "mud clean"), ("mud build", "mud build --release"),
                          ("mud build", "mud add zlib"), ("mud test", "mud status")):
        s.note(f"`{first}` and, a second later, `{second}`")
        for part in range(12):
            with open(s.cwd / f"src/part{part}.cpp", "a", encoding="utf-8") as out:
                out.write("// again\n")
        one = s.begin(first)
        time.sleep(4)
        two = s.begin(second)
        s.end(first, one, code="any")
        s.end(second, two, code="any")
    s.run("mud run", has=["hello from fmt"])
    s.note("a server runs in one terminal while the other builds")
    s.write("src/main.cpp", '#include <chrono>\n#include <iostream>\n#include <thread>\n\nint main() {\n'
            '  std::cout << "serving" << std::endl;\n  std::this_thread::sleep_for(std::chrono::seconds(45));\n}\n')
    s.run("mud build")
    one = s.begin("mud run")
    time.sleep(10)
    s.run("mud build", lacks=["error:"])
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud run", code="any")
    s.end("mud run", one)
    s.run("mud run", has=["hello from fmt"])


HANDLES = """#include <windows.h>

#include <cstdio>
#include <fstream>

static HANDLE stopped;

static BOOL WINAPI on_stop(DWORD) {
  SetEvent(stopped);
  return TRUE;
}

int main() {
  stopped = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  SetConsoleCtrlHandler(on_stop, TRUE);
  std::puts("serving");
  std::fflush(stdout);
  std::ofstream("started.txt") << "yes";
  WaitForSingleObject(stopped, 60000);
  std::puts("saving");
  std::fflush(stdout);
  Sleep(4000);
  std::ofstream("saved.txt") << "yes";
  std::puts("saved");
  return 0;
}
"""


def stops(report):
    install(report)
    work = home() / "stops"
    waits = ('#include <chrono>\n#include <fstream>\n#include <iostream>\n#include <thread>\n\nint main() {\n'
             '  std::cout << "waiting" << std::endl;\n  std::ofstream("started.txt") << "yes";\n'
             '  std::this_thread::sleep_for(std::chrono::seconds(40));\n}\n')

    def stopped(name, line, pattern, shell="cmd.exe", **variables):
        fresh = work / f"home-{name}"
        s = Session(report, f"80 Ctrl-C, {name}", shell, work / name, MUD_HOME=str(fresh), **variables)
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.note(f"Ctrl-C a second after {pattern} is there")
        s.run(line, code=None, interrupt_at=str(fresh / pattern), lacks=["error:"], slow=60)
        s.run("mud run", has=["hello from fmt"], lacks=["warning:"])
        s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
        return s

    stopped("tools", "mud build", "tools/*")
    stopped("unpacking", "mud build", "tools/cmake*/**/share", shell="PowerShell")
    stopped("fetch", "mud build", "src/*")
    stopped("configure", "mud build", "build/fmt-*/CMakeCache.txt", shell="Git Bash")
    stopped("install", "mud build", "store/fmt-*")

    s = Session(report, "81 Ctrl-C, the project", "cmd.exe", work / "own")
    s.run("mud new own")
    s.cd("own")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud build")
    for part in range(40):
        s.write(f"src/part{part}.cpp", f"#include <iostream>\n#include <regex>\n\nbool part{part}() "
                f'{{ return std::regex_match("{part}", std::regex("[0-9]+")); }}\n')
    s.note("Ctrl-C while the project compiles")
    s.run("mud build", code=None, interrupt_at=str(s.cwd / ".mud/build/dev/**/part*.obj"), lacks=["error:"])
    s.run("mud run", has=["hello from fmt"])
    s.note("Ctrl-C while mud add works, and what is in the files then")
    s.run("mud add zlib", code=None, interrupt_at=str(s.cwd / "mud.toml"))
    s.run("type mud.toml & type mud.lock")
    s.run("mud run", has=["hello from fmt"])

    s.note("Ctrl-C while the program runs")
    s.write("src/main.cpp", waits)
    s.run("mud run", code=None, interrupt_at=str(s.cwd / "started.txt"), lacks=["error:"])
    (s.cwd / "started.txt").unlink(missing_ok=True)
    s.note("one that takes four seconds to end well: saved.txt has to be there")
    s.write("src/main.cpp", HANDLES)
    s.run("mud build")
    s.run(".mud\\build\\dev\\bin\\own.exe", interrupt_at=str(s.cwd / "started.txt"), has=["saved"])
    (s.cwd / "started.txt").unlink(missing_ok=True)
    (s.cwd / "saved.txt").unlink(missing_ok=True)
    s.run("mud run", code="any", interrupt_at=str(s.cwd / "started.txt"), has=["saved"])
    if not (s.cwd / "saved.txt").exists():
        s.problem("mud run", "the program did not get to save its file after Ctrl-C")
    (s.cwd / "started.txt").unlink(missing_ok=True)
    s.note("Ctrl-C while a test runs")
    s.write("tests/slow.cpp", waits)
    s.run("mud test", code=None, interrupt_at=str(s.cwd / "started.txt"), lacks=["error:"])
    s.write("tests/slow.cpp", "int main() {}\n")
    s.run("mud test", has=["100% tests passed"])


# ---------------------------------------------------------------- the compilers of a machine


def compilers(report):
    install(report)
    mingw = "C:\\mingw64\\bin"
    llvm = "C:\\Program Files\\LLVM\\bin"

    def project(s, name, **expected):
        s.run(f"mud new {name}")
        s.cd(name)
        s.run("mud run", **expected)
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)

    s = Session(report, "82 MinGW first on PATH", "PowerShell", home() / "mingw")
    s.env["PATH"] = f"{mingw};{s.env['PATH']}"
    s.run("g++ --version")
    s.run("mud doctor")
    project(s, "first", has=["Hello from first!"])
    s.run("mud run", has=["hello from fmt"])
    s.note("as docs/compilers.md chooses one")
    s.run("$env:CC = 'gcc'; $env:CXX = 'g++'; mud doctor", lacks=["fail "])
    s.run("$env:CC = 'gcc'; $env:CXX = 'g++'; mud run", has=["hello from fmt"])
    s.run("$env:CXX = 'g++'; mud run", code="any")
    s.run("mud run", has=["hello from fmt"])

    installer = Path("C:/Program Files (x86)/Microsoft Visual Studio/Installer")
    instances = Path("C:/ProgramData/Microsoft/VisualStudio/Packages/_Instances")
    shutil.move(instances, SHARED / "instances-2025")
    installer.rename(installer.with_name("Installer-aside"))
    s = Session(report, "83 only clang-cl", "PowerShell", home() / "clang")
    s.note("a machine with LLVM and no Visual Studio")
    s.env["PATH"] += f";{llvm}"
    s.run("clang-cl --version")
    s.run("mud doctor", code="any")
    s.run("mud new only")
    s.cd("only")
    s.run("mud build", code="any")
    s.run("$env:CC = 'clang-cl'; $env:CXX = 'clang-cl'; mud doctor", code="any")
    s.run("$env:CC = 'clang-cl'; $env:CXX = 'clang-cl'; mud build", code="any")
    s.run("$env:CC = 'clang'; $env:CXX = 'clang++'; mud build", code=1, has=["Visual Studio is not installed"])

    s = Session(report, "84 only MinGW", "PowerShell", home() / "mingw-only")
    s.env["PATH"] = f"{mingw};{s.env['PATH']}"
    s.run("mud doctor", code="any")
    s.run("mud new only")
    s.cd("only")
    s.run("mud run", code=1, has=["set CC to gcc and CXX to g++"])
    s.note("a new window with CC and CXX set")
    s.env.update(CC="gcc", CXX="g++")
    s.run("mud doctor", code="any")
    s.run("mud run", has=["Hello from only!"])
    s.run("mud add fmt zlib")
    s.write("src/main.cpp", FMT_MAIN)
    s.write("tests/adds.cpp", "int main() { return 0; }\n")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud test", has=["100% tests passed"])
    s.run("mud build --release")

    s = Session(report, "86 only Visual Studio 2019", "PowerShell", home() / "vs2019")
    installer.with_name("Installer-aside").rename(installer)
    subprocess.run(["curl.exe", "-fsSLo", "C:/first-hour/vs2019.exe", "https://aka.ms/vs/16/release/vs_buildtools.exe"], check=True)
    subprocess.run(["C:/first-hour/vs2019.exe", "--quiet", "--wait", "--norestart", "--nocache", "--add",
                    "Microsoft.VisualStudio.Workload.VCTools", "--includeRecommended"], check=False)
    s.note(f"installed: {vswhere('-all', '-products', '*', '-property', 'displayName')}")
    s.run("mud doctor")
    project(s, "older", has=["Hello from older!"])
    s.write("tests/adds.cpp", "int main() { return 0; }\n")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud test", has=["100% tests passed"])
    s.write("mud.toml", (s.cwd / "mud.toml").read_text(encoding="utf-8").replace("cpp = 20", "cpp = 23"))
    s.run("mud build", code="any")
    s.write("mud.toml", (s.cwd / "mud.toml").read_text(encoding="utf-8").replace("cpp = 23", "cpp = 26"))
    s.run("mud build", code=1, has=["asks for C++26"])
    s.run("mud build -v", code=1)
    s.note("without git")
    s.write("mud.toml", (s.cwd / "mud.toml").read_text(encoding="utf-8").replace("cpp = 26", "cpp = 20"))
    path = s.env["PATH"]
    s.env["PATH"] = ";".join(folder for folder in path.split(";") if "Git" not in folder)
    s.env["MUD_HOME"] = str(home() / "home-no-git")
    s.run("mud build", code=1, has=["winget install Git.Git"])
    s.env["PATH"] = path
    del s.env["MUD_HOME"]

    s = Session(report, "87 the advice, in cmd.exe", "cmd.exe", home() / "advice")
    shutil.move(instances, SHARED / "instances-2019")
    installer.rename(installer.with_name("Installer-aside"))
    s.run("mud new hello")
    s.cd("hello")
    said = s.run("mud build", code=1, has=["winget"])
    installer.with_name("Installer-aside").rename(installer)
    s.env["PATH"] += ";" + os.path.expandvars("%LOCALAPPDATA%\\Microsoft\\WindowsApps")
    told = re.search(r"`(winget install [^`]*)`", said.text)
    if told:
        s.run(told[1] + " --accept-source-agreements --accept-package-agreements", code="any", timeout=1200, slow=900)
    s.run("mud run", has=["Hello from hello!"])
    s.note("these Build Tools have no compiler for ARM64")
    s.write("arm.cmake", "set(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR ARM64)\n")
    s.run("mud build --toolchain arm.cmake", code=1, has=["Visual Studio Installer"])


# ---------------------------------------------------------------- shared libraries, and Windows on ARM


def machine_of(program):
    data = Path(program).read_bytes()
    at = int.from_bytes(data[0x3C:0x40], "little")
    return {0x8664: "x64", 0xAA64: "ARM64", 0x14C: "x86"}.get(int.from_bytes(data[at + 4:at + 6], "little"), "unknown")


def features(report):
    install(report)
    s = Session(report, "88 a shared library", "PowerShell", home() / "shared")
    s.run("mud new viewer")
    s.cd("viewer")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.write("tests/adds.cpp", '#include <fmt/format.h>\n\nint main() { return fmt::format("{}", 1) == "1" ? 0 : 1; }\n')
    s.run("mud run", has=["hello from fmt"])
    s.write("mud.toml", '[package]\nname = "viewer"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\n'
            'fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }\n')
    s.run("mud run", has=["hello from fmt"])
    s.run("mud test", has=["100% tests passed"])
    s.run("mud status")
    s.run("Get-ChildItem .mud/build/dev/bin -Name")
    program = str(s.cwd / ".mud/build/dev/bin/viewer.exe").replace("/", "\\")
    folder = s.cwd
    s.cwd = Path("C:/")
    s.note("from another folder, and as a double-click starts it")
    s.run(f"& '{program}'", has=["hello from fmt"])
    s.run(f"(Start-Process -Wait -PassThru -FilePath '{program}' -WorkingDirectory C:\\Windows).ExitCode", has=["0"])
    s.cwd = folder
    s.run("mud build --release", has=["Finished release"])
    s.run("Copy-Item -Recurse .mud/build/release/bin ../given; ../given/viewer.exe", has=["hello from fmt"])
    s.note("two shared ones, and one built against the other")
    s.write("mud.toml", '[package]\nname = "viewer"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\n'
            'fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }\n'
            'spdlog = { version = "1", options = { BUILD_SHARED_LIBS = true } }\n'
            'zlib = { version = "*", options = { BUILD_SHARED_LIBS = true } }\n')
    s.write("src/main.cpp", '#include <spdlog/spdlog.h>\n#include <zlib.h>\n\nint main() { spdlog::info("zlib {}", zlibVersion()); }\n')
    s.run("mud run", has=["zlib 1."])
    s.run("Get-ChildItem .mud/build/dev/bin -Name")
    s.note("those the guide says cannot be shared")
    for name, version in (("pugixml", "*"), ("sqlite3", "3"), ("tinyxml2", "*"), ("yyjson", "*")):
        s.write("mud.toml", '[package]\nname = "viewer"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\nfmt = "12.2.1"\n'
                f'{name} = {{ version = "{version}", options = {{ BUILD_SHARED_LIBS = true }} }}\n')
        s.write("src/main.cpp", {"pugixml": "#include <pugixml.hpp>\nint main() { pugi::xml_document d; return d.load_string(\"<a/>\") ? 0 : 1; }\n",
                                 "sqlite3": "#include <sqlite3.h>\nint main() { return sqlite3_libversion() ? 0 : 1; }\n",
                                 "tinyxml2": "#include <tinyxml2.h>\nint main() { tinyxml2::XMLDocument d; return d.Parse(\"<a/>\"); }\n",
                                 "yyjson": "#include <yyjson.h>\nint main() { return yyjson_version() ? 0 : 1; }\n"}[name])
        s.run("mud run", code="any")
    s.note("the static runtime")
    s.write("mud.toml", '[package]\nname = "viewer"\nversion = "0.1.0"\ncpp = 20\n\n[build]\nmsvc-runtime = "static"\n\n'
            '[dependencies]\nfmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }\n')
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud run", code="any")
    s.note("and back to static")
    s.write("mud.toml", '[package]\nname = "viewer"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\nfmt = "12.2.1"\n')
    s.run("mud run", has=["hello from fmt"])
    s.run("Get-ChildItem .mud/build/dev/bin -Name")

    s = Session(report, "89 Windows on ARM", "PowerShell", home() / "arm")
    s.run("mud new tablet")
    s.cd("tablet")
    s.run("mud add fmt zlib")
    s.write("src/main.cpp", FMT_MAIN)
    s.write("tests/adds.cpp", "int main() { return 0; }\n")
    s.run("mud run", has=["hello from fmt"])
    s.write("cmake/windows-arm64.cmake", "# cmake/windows-arm64.cmake\nset(CMAKE_SYSTEM_NAME Windows)\nset(CMAKE_SYSTEM_PROCESSOR ARM64)\n")
    s.run("mud build --toolchain cmake/windows-arm64.cmake", has=["ARM64"])
    for built in sorted((s.cwd / ".mud").glob("**/tablet.exe")):
        s.note(f"{built.relative_to(s.cwd)} is for {machine_of(built)}")
    s.run("mud run --toolchain cmake/windows-arm64.cmake", code="any")
    s.run("mud test --toolchain cmake/windows-arm64.cmake", code="any")
    s.run("mud build --toolchain cmake\\windows-arm64.cmake --release")
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("mud build --toolchain cmake/nothing.cmake", code="any")
    s.note("named in mud.toml, with a shared library")
    s.write("mud.toml", '[package]\nname = "tablet"\nversion = "0.1.0"\ncpp = 20\n\n[dependencies]\n'
            'fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }\n\n[cmake]\ntoolchain = "cmake/windows-arm64.cmake"\n')
    s.run("mud build")
    s.run("Get-ChildItem -Recurse .mud -Include *.dll, *.exe -Name")
    for built in sorted((s.cwd / ".mud").glob("**/bin/*.*")):
        if built.suffix in (".exe", ".dll"):
            s.note(f"{built.relative_to(s.cwd)} is for {machine_of(built)}")
    s.shell = "Developer Command Prompt"
    s.run("mud build")
    s.shell = "PowerShell"
    s.note("a Visual Studio without the tools for ARM64")
    aside = []
    for tools in Path(studio(), "VC/Tools/MSVC").iterdir():
        for host in tools.glob("bin/Host*/arm64"):
            host.rename(host.with_name("arm64-aside"))
            aside.append(host)
    s.run("mud clean")
    s.run("mud build", code="any")
    for host in aside:
        host.with_name("arm64-aside").rename(host)
    s.run("mud build")


PARTS = {part.__name__: part for part in (start, documents, stranger, existing, faults, paths, tools,
                                         grow, web, fetching, manifests, odd, stops, compilers, features)}


# ---------------------------------------------------------------- setting up


class _Startup(ctypes.Structure):
    _fields_ = [("cb", ctypes.c_uint32), ("reserved", ctypes.c_wchar_p), ("desktop", ctypes.c_wchar_p),
                ("title", ctypes.c_wchar_p)] + [(f"n{i}", ctypes.c_uint32) for i in range(8)] + [
                ("show", ctypes.c_uint16), ("size2", ctypes.c_uint16), ("reserved2", ctypes.c_void_p),
                ("stdin", ctypes.c_void_p), ("stdout", ctypes.c_void_p), ("stderr", ctypes.c_void_p)]


class _Process(ctypes.Structure):
    _fields_ = [("process", ctypes.c_void_p), ("thread", ctypes.c_void_p), ("pid", ctypes.c_uint32),
                ("tid", ctypes.c_uint32)]


def as_stranger(arguments):
    """Runs this file as a new user, with a profile of its own, who is no administrator."""
    password = secrets.token_urlsafe(18) + "aA1!"
    subprocess.run(["net", "user", STRANGER, password, "/add", "/y"], check=True, stdout=subprocess.DEVNULL)
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline([sys.executable, *arguments]))
    startup = _Startup(cb=ctypes.sizeof(_Startup))
    process = _Process()
    advapi = ctypes.WinDLL("advapi32", use_last_error=True)
    with_profile, unicode_environment, new_console = 1, 0x400, 0x10
    if not advapi.CreateProcessWithLogonW(STRANGER, ".", password, with_profile, None, line,
                                          unicode_environment | new_console, None, str(SHARED),
                                          ctypes.byref(startup), ctypes.byref(process)):
        raise ctypes.WinError(ctypes.get_last_error())
    kernel = ctypes.WinDLL("kernel32")
    kernel.WaitForSingleObject(ctypes.c_void_p(process.process), 50 * 60 * 1000)
    code = ctypes.c_uint32()
    kernel.GetExitCodeProcess(ctypes.c_void_p(process.process), ctypes.byref(code))
    print(f"the part of {STRANGER} ended with {code.value:#x}")


def serve(dist):
    www = SHARED / "www"
    shutil.copytree(dist, www)
    shutil.copy(REPO / "install.ps1", www)
    return subprocess.Popen([sys.executable, "-m", "http.server", str(PORT), "--bind", "127.0.0.1",
                             "--directory", str(www)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def as_windows_is():
    """What the CI's image changes, back as Windows and Git for Windows come."""
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\FileSystem", 0,
                        winreg.KEY_SET_VALUE) as key:
        winreg.SetValueEx(key, "LongPathsEnabled", 0, winreg.REG_DWORD, 0)
    subprocess.run(["git", "config", "--system", "core.longpaths", "false"], check=True)
    subprocess.run(["git", "config", "--system", "core.autocrlf", "true"], check=True)
    # A new console is a window of conhost, not a tab of Windows Terminal, which keeps no more of
    # what was shown than its height and reads escape sequences unasked: the older of the two is
    # where a program goes wrong.
    with winreg.CreateKey(winreg.HKEY_CURRENT_USER, r"Console\%%Startup") as key:
        for name in ("DelegationConsole", "DelegationTerminal"):
            winreg.SetValueEx(key, name, 0, winreg.REG_SZ, "{B23D10C0-E52E-411E-9D5B-C09FDF709C7D}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dist", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("parts", nargs="+", choices=PARTS)
    given = parser.parse_args()
    for stream in (sys.stdout, sys.stderr):
        if stream:
            stream.reconfigure(encoding="utf-8")

    if not given.dist:  # started by as_stranger(): one part, in its own console
        play(given.parts, given.out)
        return 0

    SHARED.mkdir()
    everyone = "*S-1-1-0:(OI)(CI)F"
    subprocess.run(["icacls", str(SHARED), "/grant", everyone], check=True, stdout=subprocess.DEVNULL)
    for part in ("tests/e2e/windows_screen.py", "tests/first_hour", "README.md", "docs"):
        source, target = REPO / part, SHARED / "repo" / part
        (shutil.copytree if source.is_dir() else shutil.copy)(source, (target.parent.mkdir(parents=True, exist_ok=True) or target))
    if Path("D:/").exists():
        Path("D:/first-hour-d").mkdir()
        subprocess.run(["icacls", "D:/first-hour-d", "/grant", everyone], check=True, stdout=subprocess.DEVNULL)
    as_windows_is()
    server = serve(given.dist)
    out = SHARED / "out"
    try:
        for part in given.parts:
            if part == "stranger":
                as_stranger(["-I", str(SHARED / "repo/tests/first_hour/sessions.py"), "--out", str(out), part])
            else:
                play([part], out)
    finally:
        server.terminate()
        shutil.copytree(out, given.out, dirs_exist_ok=True)
    return summary(given.out, given.parts)


def play(parts, out):
    for part in parts:
        report = Report(out, part)
        started = time.monotonic()
        try:
            PARTS[part](report)
        except Exception:  # the other parts are still worth reading
            report.problems.append(f"{part} stopped:\n{traceback.format_exc()}")
        report.rows.append([part, "(the whole part)", 0, round(time.monotonic() - started)])
        report.save()


def summary(out, parts):
    text = []
    problems = []
    for part in parts:
        file = out / f"{part}.json"
        if not file.exists():
            problems.append(f"{part} left no report")
            continue
        report = json.loads(file.read_text(encoding="utf-8"))
        problems += [f"{part}: {problem}" for problem in report["problems"]]
        text += ["", f"### {part}", "", "| Session | Command | Exit | Seconds |", "|---|---|---|---|"]
        text += ["| " + " | ".join(str(cell).replace("|", "\\|").replace("\n", " ") for cell in row) + " |"
                 for row in report["rows"]]
    head = ["## Problems", ""] + [f"- {problem}" for problem in problems] if problems else ["No problems."]
    print("\n".join(head))
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as shown:
            shown.write("\n".join(head + text) + "\n")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
