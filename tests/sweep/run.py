#!/usr/bin/env python3
"""Builds real CMake projects in wrapped mode and records what happened.

    run.py --list [--only a,b] [--system linux]      the projects, one per line
    --file <toml>                                    another list than projects.toml
    run.py --plan --systems linux,macos [--only ...] [--shards N]
                                                     a GitHub Actions matrix, as JSON
    run.py --mud <mud> --system <s> --work <dir> --out <dir> <name>...
                                                     build those projects, one after another
    run.py --merge <dir>... --out <dir>              one results.json and results.md

For each project: a shallow clone at its tag, and its `setup` commands (what its own
instructions install). Then the control: plain CMake with Ninja, in a copy of the clone, with
the same build type and options. Then `mud build` in the clone with no manifest (or with the
manifest its `options` need); while the build fails on a lookup that mud's error names as a
library of the index, `mud add` it and build again; then a second `mud build` with nothing
changed (timed), `mud test` and the project's `run` command. A failure is classified by
`classify`. The projects are described in projects.toml, beside this file.

What the comparison is for: every project plain CMake builds, `mud build` must build, at once
and with nothing added. With --isolated there is no control: the project is given a mud.toml
that takes nothing from the machine, and the libraries come from the index.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import signal
import stat
import subprocess
import sys
import time
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
SYSTEMS = ("linux", "macos", "windows")
SIZES = ("small", "medium", "large", "huge")
CAP_MINUTES = {"small": 25, "medium": 45, "large": 150, "huge": 300}
SHARD_WEIGHT = {"small": 1, "medium": 3}
JOB_MINUTES = 355  # GitHub stops a job after six hours
SETUP_CAP_S = 90 * 60
TEST_CAP_S = 15 * 60
RUN_CAP_S = 5 * 60
MAX_ADDS = 20

CLASSES = {
    "mud": "problem in mud",
    "index": "missing from the index",
    "system": "not on this system",
    "timeout": "time cap",
    "runner": "runner",
    "unknown": "unclassified",
}

# ---------------------------------------------------------------------------------------------
# Projects


def load_projects(path: Path = HERE / "projects.toml") -> list[dict]:
    with open(path, "rb") as fh:
        projects = tomllib.load(fh)["project"]
    names = set()
    for p in projects:
        for key in ("name", "repo", "systems", "size", "from"):
            if key not in p:
                raise SystemExit(f"{path}: project {p.get('name', '?')} has no `{key}`")
        if p["name"] in names:
            raise SystemExit(f"{path}: project {p['name']} is listed twice")
        names.add(p["name"])
        if ("tag" in p) == ("rev" in p):
            raise SystemExit(f"{path}: project {p['name']} needs one of `tag` and `rev`")
        if p["size"] not in SIZES:
            raise SystemExit(f"{path}: project {p['name']}: unknown size {p['size']}")
        unknown = set(p["systems"]) - set(SYSTEMS)
        if unknown:
            raise SystemExit(f"{path}: project {p['name']}: unknown systems {sorted(unknown)}")
    return projects


def select(projects: list[dict], only: str) -> list[dict]:
    """The projects named, in order. `name@system` keeps that project on that system alone
    (for a rerun of what failed on one system)."""
    wanted = [n.strip() for n in only.split(",") if n.strip()]
    if not wanted:
        return projects
    by_name = {p["name"]: p for p in projects}
    chosen: dict[str, dict] = {}
    for item in wanted:
        name, _, system = item.partition("@")
        if name not in by_name or (system and system not in SYSTEMS):
            raise SystemExit(f"unknown project or system: {item}")
        if not system:
            chosen[name] = by_name[name]
            continue
        p = chosen.setdefault(name, dict(by_name[name], systems=[]))
        if system in by_name[name]["systems"] and system not in p["systems"]:
            p["systems"] = p["systems"] + [system]
    return list(chosen.values())


def plan(projects: list[dict], systems: list[str], shards: int, control: bool = True,
         windows_image: str = "windows-latest", moves: bool = False,
         macos_image: str = "") -> list[dict]:
    """Matrix entries: each large or huge project in a job of its own, the rest in shards
    balanced by size. With the control build every project is built twice. The moves of every
    library (moved.py) have a job for each project, on macOS on an Intel Mac: there are more. (But
    Homebrew has nothing ready made for those: a project with much of it needs Apple silicon.)"""
    builds = 2 if control else 1
    include = []
    for system in systems:
        here = [p for p in projects if system in p["systems"]]
        alone = [p for p in here if moves or p["size"] in ("large", "huge")]
        rest = [p for p in here if p not in alone]
        for p in alone:
            cap = p.get("cap", CAP_MINUTES[p["size"]])
            include.append({"system": system, "label": p["name"], "projects": p["name"],
                            "timeout": JOB_MINUTES if moves else
                            min(JOB_MINUTES, cap * builds + 60)})
        count = max(1, min(shards, len(rest)))
        bins: list[list[dict]] = [[] for _ in range(count)]
        weights = [0] * count
        for p in sorted(rest, key=lambda p: -SHARD_WEIGHT[p["size"]]):
            i = weights.index(min(weights))
            bins[i].append(p)
            weights[i] += SHARD_WEIGHT[p["size"]]
        for i, group in enumerate(bins):
            if not group:
                continue
            caps = sum(p.get("cap", CAP_MINUTES[p["size"]]) for p in group)
            include.append({"system": system, "label": f"shard {i + 1}/{count}",
                            "projects": ",".join(p["name"] for p in group),
                            "timeout": min(JOB_MINUTES, caps * builds + 30)})
    for entry in include:
        entry["id"] = entry["system"] + "-" + re.sub(r"[^A-Za-z0-9._-]+", "-", entry["label"])
        entry["os"] = {"linux": "ubuntu-24.04", "macos": macos_image or ("macos-15-intel" if moves else "macos-15"),
                       "windows": windows_image}[entry["system"]]
    return include


# ---------------------------------------------------------------------------------------------
# Classifying a failure

# The allowlists of docs/contracts/interception.md: what the platform or the machine provides.
SYSTEM_PACKAGES = {
    "Threads", "OpenGL", "OpenMP", "Iconv", "Intl", "Backtrace", "X11", "Wayland", "ALSA",
    "PulseAudio", "PipeWire", "EGL", "GLX", "udev", "DBus1", "xkbcommon", "Curses", "Cups",
    "GLUT", "OpenCL", "BLAS", "LAPACK",
}
TOOLS = {"PkgConfig", "Git", "Perl", "FLEX", "BISON", "Python", "Python3", "PythonInterp",
         "Doxygen", "Patch", "Java", "Ruby", "Gettext", "Sphinx", "Pandoc"}

# Headers that belong to one system: missing elsewhere means the project does not support it.
PLATFORM_HEADER = re.compile(
    r"^(windows|winsock2?|ws2tcpip|d3d\w*|dxgi\w*|dinput|xinput|mmsystem|shlobj|commctrl|"
    r"tchar|io|direct|conio|atlbase|wrl/.*|unistd|pwd|grp|termios|dlfcn|poll|"
    r"sys/(mman|ioctl|socket|wait|select|resource|epoll|inotify|prctl|sysctl|un|utsname)|"
    r"netinet/.*|arpa/.*|linux/.*|mach/.*|mach-o/.*|libproc|"
    r"CoreFoundation/.*|Cocoa/.*|Foundation/.*|IOKit/.*|AppKit/.*|Metal/.*|"
    r"X11/.*|GL/glx|wayland-.*|alsa/.*|execinfo|malloc)\.h$")

DOWNLOAD = re.compile(
    r"file DOWNLOAD|Failed to download|download failed|error downloading|"
    r"Could not resolve (host|proxy)|127\.0\.0\.1:9|unable to access 'https?:|"
    r"ExternalProject|Failed to connect to|Could not connect to server|"
    r"Downloading\s+https?://\S+\s+failed", re.I)
UNSUPPORTED = re.compile(
    r"(platform|system|compiler|operating system|OS) (is )?(not|un)supported|"
    r"unsupported (platform|system|compiler|operating system|OS)|not supported on|"
    r"only supported (on|with)|only (works|builds) on|requires (Windows|Linux|macOS|MSVC|GCC)|"
    r"MSVC is not supported|is not supported by MSVC", re.I)
COMPILE_ERROR = re.compile(
    r"^(?:[^\s].*?:\d+(?::\d+)?: (?:fatal )?error: .*"
    r"|.*\b(?:fatal )?error C\d{4}: .*"
    r"|.*\berror LNK\d{4}: .*|LINK : fatal error .*"
    r"|.*undefined reference to .*|Undefined symbols for architecture .*"
    r"|ld: .*not found.*|clang: error: .*|collect2: error: .*"
    r"|ninja: error: .*)$", re.M)
CMAKE_ERROR = re.compile(r"^CMake Error.*$", re.M)
MUD_ERROR = re.compile(r"^error: (.*)$", re.M)
# "add it with: mud add <name>", or any help that names that command, alone or before a comma
# or a semicolon and another way out ("..., or leave it to this machine with ...", "...; `mud
# init` writes ..."); not `mud add <name> --git <url>`. A Windows log ends its lines in \r.
ADD_HELP = re.compile(
    r"^[ \t]*help: (?:.*?: )?mud add ([A-Za-z0-9_.+-]+)(?: [A-Za-z0-9_.+-]+)*[ \t]*(?:[,;].*)?\r?$", re.M)
# A lookup mud answered "not found" that an index library could answer, listed before the error.
MISSING_ADD = re.compile(r"^\s*Missing `[^`]+` \([^)]*\): mud add ([^\s,;]+)\s*$", re.M)


def index_names(libraries: Path = REPO / "index" / "libraries") -> dict[str, str]:
    """Every name the index answers, lower-cased, to its package."""
    names: dict[str, str] = {}
    for path in sorted(libraries.glob("*/library.toml")):
        with open(path, "rb") as fh:
            entry = tomllib.load(fh)
        package = entry.get("name", path.parent.name)
        for name in [package, *entry.get("find", [])]:
            names[name.lower()] = package
    return names


def cmake_block(text: str, start: int) -> str:
    """A `CMake Error` message: its first line and the indented lines after it."""
    lines = text[start:].splitlines()
    block = [lines[0]]
    for line in lines[1:]:
        if line.strip() and not line.startswith((" ", "\t")):
            break
        block.append(line)
    return "\n".join(line.rstrip() for line in block).strip()


def first_error(text: str) -> str:
    """The earliest CMake, compiler or linker error of a log; else mud's own error."""
    found = []
    m = CMAKE_ERROR.search(text)
    if m:
        found.append((m.start(), cmake_block(text, m.start())))
    m = COMPILE_ERROR.search(text)
    if m:
        found.append((m.start(), m.group(0).strip()))
    if found:
        return min(found)[1]
    m = MUD_ERROR.search(text)
    return m.group(0).strip() if m else ""


def mud_error(text: str) -> tuple[str, str]:
    """mud's last `error:` line and the `help:` line after it."""
    found = list(MUD_ERROR.finditer(text))
    if not found:
        return "", ""
    last = found[-1]
    rest = text[last.end():].lstrip("\r\n").splitlines()
    help_line = rest[0].strip() if rest and rest[0].strip().startswith("help:") else ""
    return last.group(1).strip(), help_line[len("help:"):].strip() if help_line else ""


def classify(text: str, system: str, names: dict[str, str] | None = None,
             timed_out: bool = False) -> dict:
    """The class of a failed build from its output: mud, index, system, timeout, runner or
    unknown, with what it names (`detail`)."""
    names = index_names() if names is None else names
    error, help_ = mud_error(text)
    first = first_error(text)
    result = {"class": "unknown", "detail": "", "first_error": first,
              "mud_error": error + (f" (help: {help_})" if help_ else "")}

    def done(cls: str, detail: str) -> dict:
        result.update({"class": cls, "detail": detail})
        return result

    if timed_out:
        return done("timeout", "")

    # mud's own one-line errors.
    if m := re.search(r"requires the CMake package `(Python\w*)`, which is neither", error):
        return done("mud", f"mud chose no Python interpreter, so `{m.group(1)}` is refused")
    if m := re.search(r"`([^`]+)` is built with `commands`, which Windows does not support", error):
        return done("mud", f"index package `{m.group(1)}` is built with `commands`, not on Windows")
    if m := re.search(r"has the name of the index package `([^`]+)`, whose source is another",
                      error):
        return done("mud", f"a FetchContent declaration named `{m.group(1)}` from another source")
    if m := re.search(r"requires the CMake package `([^`]+)`, which is neither", error):
        return done("index", m.group(1))
    if m := re.search(r"fetches `([^`]+)`(?: from (\S+))?, which is neither", error):
        return done("index", m.group(1) + (f" ({m.group(2)})" if m.group(2) else ""))
    if m := re.search(r"requires `([^`]+)`, a system package that is not installed", error):
        return done("system", f"system package {m.group(1)}")
    if m := re.search(r"`([^`]+)` needs `[^`]+`, which is not installed", error):
        if "this recipe is not one for Windows" in help_:
            return done("index", f"`{m.group(1)}` has no Windows recipe")
    if "not a submodule of" in error:
        return done("mud", error)
    if "mud stopped a download it made" in error:
        return done("mud", "FetchContent_Populate, which mud does not answer"
                    if "FetchContent_Populate" in error else
                    "a download during configure with no hash")
    if m := re.search(r"needs `([^`]+)`, which is not installed", error):
        return done("system", f"tool {m.group(1)}")
    if m := re.search(r"`([^`]+)` \((?:find_program of ([^,)]+)|find_package)(?:, optional)?\) "
                      r"found nothing", help_):
        return done("system", f"tool {m.group(2) or m.group(1)}")
    if m := re.search(r"(?:requires the CMake package|fetches) `([^`]+)`.*which is in the index",
                      error):
        return done("mud", f"`{m.group(1)}` still missing after mud add")
    if "does not satisfy" in error:
        return done("mud", error)
    if re.search(r"before project\(\)|has no project\(\) call|replaced mud's toolchain|"
                 r"replaced mud's dependency hook|invalid package name|or newer, and mud's CMake",
                 error):
        return done("mud", error)
    if m := re.match(r"(configuring|building|installing) `([^`]+)` failed", error):
        if ".log" in help_:
            return done("mud", f"index package `{m.group(2)}` fails at {m.group(1)}")
    if m := re.search(r"`([^`]+)` (installs no (usable )?CMake package|installs a shared library|"
                      r"installs nothing|is broken|installs .*, outside its prefix)", error):
        return done("mud", f"index package `{m.group(1)}`: {m.group(2)}")
    if re.search(r"cannot link .*: its CMake package", error):
        return done("mud", error)
    if re.search(r"tag or branch|could not fetch|failed to fetch|Could not resolve host", error,
                 re.I):
        return done("runner", error)

    # The project's own configure or build failed: read its first error.
    if m := (re.search(r"No package '([^']+)' found", text)
             or re.search(r"Package '([^']+)',? required by '[^']*', not found", text)
             or re.search(r"(?s)Checking for modules? '([^']+)'.{0,400}?"
                          r"A required package was not found", text)):
        module = re.split(r"[<>=\s]", m.group(1).strip())[0]
        return done("index", f"{module} (pkg-config)")
    if m := re.search(r"Could NOT find (\S+?)(?:\s|\(|$)", first, re.M):
        name = m.group(1)
        if name in TOOLS or name.startswith("Python"):
            return done("system", f"tool {name}")
        if name in SYSTEM_PACKAGES:
            return done("system", f"system package {name}")
        if name.lower() in names:
            return done("mud", f"index package `{names[name.lower()]}` not found by the "
                               f"project's own Find{name}")
        return done("index", name)
    if re.search(r'unable to find a build program corresponding to "Ninja"', first):
        return done("mud", "a nested CMake (ExternalProject) cannot find mud's Ninja")
    if DOWNLOAD.search(first):
        return done("mud", "downloads during configure, which mud blocks")
    if re.search(r"\bPandoc\b", first):
        return done("system", "tool pandoc")
    if UNSUPPORTED.search(first):
        return done("system", next(l.strip() for l in first.splitlines() if UNSUPPORTED.search(l)))
    header = re.search(r"(?:fatal error: |error: |Cannot open include file: )'([^']+)'(?: file)? "
                       r"not found|fatal error: ([^:\s]+): No such file or directory|"
                       r"Cannot open include file: '([^']+)'", first)
    if header:
        name = next(g for g in header.groups() if g)
        if re.match(r"vulkan/", name):
            return done("index", "vulkan (headers and loader)")
        if PLATFORM_HEADER.match(name):
            return done("system", f"header {name}")
        return done("unknown", f"header {name} not found")
    return done("unknown", "")


# ---------------------------------------------------------------------------------------------
# Running commands


def kill_tree(proc: subprocess.Popen) -> None:
    if os.name == "nt":
        subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    else:
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass


def run(cmd: list[str], cwd: Path, log: Path, timeout: float, env: dict | None = None) -> dict:
    """Runs a command with its output in `log`. Returns exit code, seconds and whether the
    time ran out."""
    started = time.monotonic()
    with open(log, "ab") as out:
        out.write(f"$ {' '.join(cmd)}\n".encode())
        out.flush()
        kwargs = {"start_new_session": True} if os.name != "nt" else {
            "creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
        proc = subprocess.Popen(cmd, cwd=cwd, stdout=out, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, env=env, **kwargs)
        timed_out = False
        try:
            code = proc.wait(timeout=max(1.0, timeout))
        except subprocess.TimeoutExpired:
            timed_out = True
            kill_tree(proc)
            code = proc.wait()
        seconds = round(time.monotonic() - started, 1)
        out.write(f"[exit {code} after {seconds}s{', timed out' if timed_out else ''}]\n"
                  .encode())
    return {"exit": code, "seconds": seconds, "timed_out": timed_out}


def read(log: Path, start: int = 0) -> str:
    with open(log, "rb") as fh:
        fh.seek(start)
        return fh.read().decode("utf-8", "replace")


def remove_tree(path: Path) -> None:
    def onerror(func, p, _exc):
        os.chmod(p, stat.S_IWRITE)
        func(p)
    if path.exists():
        shutil.rmtree(path, onerror=onerror)


def git_env() -> dict:
    env = dict(os.environ)
    env["GIT_LFS_SKIP_SMUDGE"] = "1"
    env["GIT_TERMINAL_PROMPT"] = "0"
    return env


def clone(repo: str, ref: dict, dest: Path, submodules, log: Path, deadline: float) -> bool:
    """A shallow clone of one tag or commit, with its submodules (all, none or a list)."""
    env = git_env()
    # A submodule given by an SSH URL is fetched over HTTPS: the runners have no SSH key.
    git = ["git", "-c", "core.longpaths=true", "-c", "advice.detachedHead=false",
           "-c", "url.https://github.com/.insteadOf=git@github.com:"]
    dest.parent.mkdir(parents=True, exist_ok=True)
    for attempt in range(2):
        remove_tree(dest)
        left = deadline - time.monotonic()
        if "tag" in ref:
            ok = run(git + ["clone", "--depth", "1", "--branch", ref["tag"], repo, str(dest)],
                     dest.parent, log, left, env)["exit"] == 0
        else:
            dest.mkdir(parents=True)
            ok = all(run(git + c, dest, log, left, env)["exit"] == 0 for c in (
                ["init", "-q"], ["remote", "add", "origin", repo],
                ["fetch", "-q", "--depth", "1", "origin", ref["rev"]],
                ["checkout", "-q", "FETCH_HEAD"]))
        if ok and submodules and (dest / ".gitmodules").exists():
            paths = [] if submodules is True else list(submodules)
            sub = git + ["submodule", "update", "--init", "--recursive", "--jobs", "8"]
            ok = run(sub + ["--depth", "1", "--", *paths], dest, log,
                     deadline - time.monotonic(), env)["exit"] == 0 or \
                run(sub + ["--", *paths], dest, log, deadline - time.monotonic(), env)["exit"] == 0
        if ok:
            return True
        if time.monotonic() > deadline:
            break
        time.sleep(10)
    return False


def toml_value(value) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    return json.dumps(str(value))


def package_name(name: str) -> str:
    slug = re.sub(r"[^a-z0-9_]+", "-", name.lower()).strip("-")
    return slug if re.match(r"[a-z]", slug) else "p-" + slug


def write_manifest(folder: Path, project: dict, isolated: bool) -> None:
    """The mud.toml of a project whose instructions give options. Like a build without one it
    takes from the machine what the machine has, unless the sweep is of isolated builds."""
    options = ", ".join(f"{k} = {toml_value(v)}" for k, v in project.get("options", {}).items())
    (folder / "mud.toml").write_text(
        f'[package]\nname = "{package_name(project["name"])}"\nversion = "0.1.0"\n\n'
        f'[cmake]\nroot = "CMakeLists.txt"\n' + ("" if isolated else 'from-machine = ["*"]\n')
        + (f"options = {{ {options} }}\n" if options else ""), encoding="utf-8")


def cmake_option(name: str, value) -> str:
    if isinstance(value, bool):
        value = "ON" if value else "OFF"
    return f"-D{name}={value}"


def setup_environment(path: Path, env: dict) -> dict:
    """`env` with what the setup commands exported: `NAME=value` lines in the file they are
    given as SWEEP_ENV. A line `PATH+=folder` puts a folder first on PATH."""
    env = dict(env)
    for line in path.read_text(encoding="utf-8").splitlines() if path.exists() else []:
        name, found, value = line.strip().partition("=")
        if not found or not name:
            continue
        if name == "PATH+":
            env["PATH"] = value + os.pathsep + env.get("PATH", "")
        else:
            env[name] = value
    return env


def developer_environment(env: dict) -> dict:
    """The environment of a Visual Studio x64 prompt over `env`, where someone who builds with
    plain CMake and Ninja on Windows types the commands."""
    vswhere = Path(env.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                   "Microsoft Visual Studio", "Installer", "vswhere.exe")
    root = subprocess.run([str(vswhere), "-latest", "-products", "*", "-requires",
                           "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                           "installationPath"], capture_output=True, text=True, check=True)
    vcvars = Path(root.stdout.strip(), "VC", "Auxiliary", "Build", "vcvarsall.bat")
    shown = subprocess.run(f'cmd /d /s /c ""{vcvars}" x64 >nul && set"', env=env,
                           capture_output=True, text=True, check=True).stdout
    env = dict(line.split("=", 1) for line in shown.splitlines() if "=" in line[1:])
    env.setdefault("CC", "cl")
    env.setdefault("CXX", "cl")
    return env


def control_build(project: dict, system: str, src: Path, home: Path, log: Path,
                  env: dict) -> dict:
    """Plain CMake with Ninja on a copy of the clone: does the project build on this machine at
    all, how long does a second build take, and what do its tests say? The copy keeps whatever a
    configure writes into its sources away from mud's build."""
    folder = home / "c"  # short: Windows paths must stay under 260 characters
    copy = folder / src.name
    result = {"result": "fail", "seconds": None, "first_error": ""}
    started = time.monotonic()
    deadline = started + project.get("cap", CAP_MINUTES[project["size"]]) * 60
    try:
        shutil.copytree(src, copy, symlinks=True)
        if system == "windows":
            env = developer_environment(env)
        build = folder / "b"
        kind = "Release" if project.get("release") else "Debug"  # as `mud build` has it
        mark = log.stat().st_size
        for command in (
                ["cmake", "-G", "Ninja", "-S", str(copy / project.get("root", ".")), "-B",
                 str(build), f"-DCMAKE_BUILD_TYPE={kind}",
                 *(cmake_option(k, v) for k, v in project.get("options", {}).items())],
                ["cmake", "--build", str(build)]):
            # Found on the PATH the setup left, which Popen on Windows would not search.
            program = shutil.which(command[0], path=env.get("PATH") or env.get("Path"))
            ran = run([program or command[0], *command[1:]], home, log,
                      deadline - time.monotonic(), env)
            if ran["exit"] != 0:
                result["result"] = "timeout" if ran["timed_out"] else "fail"
                result["first_error"] = first_error(read(log, mark))
                break
        else:
            result.update({"result": "built", "seconds": round(time.monotonic() - started, 1)})
            again = run([program or command[0], *command[1:]], home, log, 30 * 60, env)
            result["rebuild_s"] = again["seconds"] if again["exit"] == 0 else None
            if project.get("tests", True):
                mark = log.stat().st_size
                program = shutil.which("ctest", path=env.get("PATH") or env.get("Path")) or "ctest"
                tested = run([program, "--test-dir", str(build)], home, log, TEST_CAP_S, env)
                text = read(log, mark)
                result["test"] = {"result": test_outcome(tested, "No tests were found" in text),
                                  "seconds": tested["seconds"], **ctest_counts(text)}
    finally:
        remove_tree(folder)
    result["seconds"] = result["seconds"] or round(time.monotonic() - started, 1)
    return result


def test_outcome(tested: dict, none: bool) -> str:
    return ("timeout" if tested["timed_out"] else "no tests" if none else
            "pass" if tested["exit"] == 0 else "fail")


def ctest_counts(text: str) -> dict:
    # "100% tests passed, 0 tests failed out of 5"; CMake 4 leaves out the ones that did not fail.
    m = re.search(r"\d+% tests passed(?:, (\d+) tests? failed)? out of (\d+)", text)
    if not m:
        m = re.search(r"Testing (\d+) tests?", text)
        return {"total": int(m.group(1))} if m else {}
    total, failed = int(m.group(2)), int(m.group(1) or 0)
    return {"passed": total - failed, "total": total}


def sweep_one(project: dict, system: str, mud: str, work: Path, out: Path,
              names: dict[str, str], isolated: bool = False) -> dict:
    name = project["name"]
    result = {
        "name": name, "system": system, "from": project["from"], "size": project["size"],
        "repo": project["repo"], "ref": project.get("tag") or project.get("rev"),
        "status": "failed", "options": bool(project.get("options")), "adds": [],
        "missing_adds": [], "attempts": [], "clone_s": None, "build_s": None, "total_s": None, "rebuild_s": None,
        "test": {"result": "not run"}, "run": {"result": "not run"},
        "class": None, "detail": "", "first_error": "", "mud_error": "",
        "isolated": isolated, "control": None, "bare": False,
    }
    if system not in project["systems"]:
        result["status"] = "unsupported"
        return result

    cap = project.get("cap", CAP_MINUTES[project["size"]]) * 60
    started = time.monotonic()
    deadline = started + cap
    home = work / name
    remove_tree(home)
    home.mkdir(parents=True)
    logs = out / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / f"{name}-{system}.log"
    log.unlink(missing_ok=True)
    src = home / name  # mud names a project without a manifest after its folder
    say = lambda text: print(f"[{name} {system}] {text}", flush=True)

    say("cloning")
    t = time.monotonic()
    ok = clone(project["repo"], project, src, project.get("submodules", True), log, deadline)
    for extra in project.get("fetch", []) if ok else []:
        ok = clone(extra["repo"], extra, (src / extra["path"]).resolve(), False, log, deadline)
    result["clone_s"] = round(time.monotonic() - t, 1)
    if not ok:
        timed_out = time.monotonic() >= deadline
        tail = [l for l in read(log).splitlines() if l.strip() and not l.startswith("[exit")]
        result.update({"class": "timeout" if timed_out else "runner", "detail": "clone failed",
                       "first_error": tail[-1] if tail else ""})
        say("clone failed")
        remove_tree(home)
        return result

    folder = src / project.get("root", ".")
    release = ["--release"] if project.get("release") else []

    # What the project's instructions have a user install and export, as shell commands, run
    # before either build.
    exported = home / "env"
    env = dict(os.environ, SWEEP_ENV=exported.as_posix())
    setup = project.get("setup", {}).get(system, [])
    bash = shutil.which("bash") or "bash"  # on Windows the one of Git, not of WSL
    if setup:
        say("setup")
    setup_end = time.monotonic() + SETUP_CAP_S
    for command in setup:
        ran = run([bash, "-ec", command], folder, log, max(60, setup_end - time.monotonic()),
                  setup_environment(exported, env))
        result["attempts"].append({"command": f"setup: {command}", **ran})
        if ran["exit"] != 0:
            result.update({"class": "runner", "detail": f"setup failed: {command[:120]}",
                           "first_error": command[:120]})
            say(result["detail"])
            remove_tree(home)
            return result
    env = setup_environment(exported, env)

    if not isolated:
        say("plain CMake")
        result["control"] = control_build(project, system, src, home, log, env)
        say(f"plain CMake: {result['control']['result']} {result['control']['first_error'][:300]}")
    # Each of the two builds has the project's whole time.
    started = time.monotonic()
    deadline = started + cap
    if project.get("options") or isolated:
        write_manifest(folder, project, isolated)

    # The libraries the project's instructions say to install, added as a user would.
    given = project.get("add", [])
    for package in given.get(system, []) if isinstance(given, dict) else given:
        added = run([mud, "add", package], folder, log, max(60, deadline - time.monotonic()), env)
        result["attempts"].append({"command": f"add {package}", **added})
        if added["exit"] != 0:
            result.update(classify(read(log), system, names, added["timed_out"]))
            result.update({"class": "mud", "detail": f"`mud add {package}` failed"})
            remove_tree(home)
            return result
        result["adds"].append(package)

    # Build; on an error that names an index library, add it and build again.
    build_started = time.monotonic()
    while True:
        say("mud build" + (f" (after adding {', '.join(result['adds'])})" if result["adds"] else ""))
        mark = log.stat().st_size
        attempt = run([mud, "build", *release], folder, log, deadline - time.monotonic(), env)
        result["attempts"].append({"command": "build", **attempt})
        if attempt["exit"] == 0:
            result["status"] = "built"
            result["bare"] = not result["adds"]
            result["build_s"] = attempt["seconds"]
            break
        text = read(log, mark)
        wanted = ADD_HELP.findall(text)
        package = wanted[-1] if wanted else None
        if not package or package in result["adds"]:
            # Else the first of the lookups mud lists as missing that `mud add` would answer.
            package = next((p for p in MISSING_ADD.findall(text) if p not in result["adds"]), None)
            if package:
                result["missing_adds"].append(package)
        if attempt["timed_out"] or not package or package in result["adds"] or \
                len(result["adds"]) >= MAX_ADDS:
            result.update(classify(text, system, names, attempt["timed_out"]))
            break
        mark = log.stat().st_size
        added = run([mud, "add", package], folder, log, max(60, deadline - time.monotonic()), env)
        result["attempts"].append({"command": f"add {package}", **added})
        if added["exit"] != 0:
            result.update(classify(read(log, mark), system, names, added["timed_out"]))
            result.update({"class": "mud", "detail": f"`mud add {package}` failed"})
            break
        result["adds"].append(package)
    result["total_s"] = round(time.monotonic() - build_started, 1)

    if result["status"] == "built":
        say(f"built in {result['build_s']}s; building again")
        again = run([mud, "build", *release], folder, log, 30 * 60, env)
        result["rebuild_s"] = again["seconds"] if again["exit"] == 0 else None
        result["rebuild"] = ("timeout" if again["timed_out"] else
                             "pass" if again["exit"] == 0 else "fail")

        if project.get("tests", True):
            say("mud test")
            mark = log.stat().st_size
            tested = run([mud, "test", *release], folder, log, TEST_CAP_S, env)
            text = read(log, mark)
            result["test"] = {"result": test_outcome(tested, "Testing no tests" in text),
                              "seconds": tested["seconds"], **ctest_counts(text)}
        else:
            result["test"] = {"result": "skipped"}

        if project.get("run"):
            say("mud run " + " ".join(project["run"]))
            mark = log.stat().st_size
            # Quiet: what remains is the program's output, or an error.
            ran = run([mud, "-q", "run", *release, *project["run"]], folder, log, RUN_CAP_S, env)
            text = read(log, mark)
            lines = [l for l in text.splitlines()[1:-1] if l.strip()]
            error, _ = mud_error(text)
            passed = ran["exit"] in project.get("run_ok", [0]) and not (error and ran["exit"] in (1, 2))
            result["run"] = {"result": "timeout" if ran["timed_out"] else
                             "pass" if passed else "fail",
                             "exit": ran["exit"], "output": (lines[0] if lines else "")[:200],
                             **({"error": error} if error and not passed else {})}
        else:
            result["run"] = {"result": "builds is the result"}
        say(f"test {result['test']['result']}, run {result['run']['result']}")
    else:
        say(f"failed: {result['class']} {result['detail']}: {result['first_error'][:300]}")
    remove_tree(home)
    return result


# ---------------------------------------------------------------------------------------------
# Reports


def seconds(value) -> str:
    if value is None:
        return ""
    value = float(value)
    if value >= 3600:
        return f"{int(value // 3600)}h{int(value % 3600 // 60):02d}m"
    if value >= 60:
        return f"{int(value // 60)}m{int(value % 60):02d}s"
    return f"{value:.1f}s"


def cell(text: str) -> str:
    return text.replace("|", "\\|").replace("\n", " ").strip()


def outcome(r: dict) -> str:
    if r["status"] == "unsupported":
        return "unsupported"
    if r["status"] != "built":
        return "fails"
    if r["adds"]:
        return "builds after adds"
    return "builds with options" if r["options"] else "builds with no manifest"


def comparison(here: list[dict]) -> list[str]:
    """The number the control is for: of the projects plain CMake builds, how many `mud build`
    builds with nothing added."""
    compared = [r for r in here if r.get("control")]
    if not compared:
        return []
    cmake = [r for r in compared if r["control"]["result"] == "built"]
    both = [r for r in cmake if r["bare"]]
    only = [r for r in cmake if not r["bare"]]
    mud = [r for r in compared if r["bare"] and r not in cmake]
    adds = [r for r in compared if r["status"] == "built" and not r["bare"] and r not in cmake]
    second = [r for r in compared if r.get("rebuild", "pass") != "pass"]
    names = lambda rs: ", ".join(r["name"] for r in rs)
    return [f"Of the {len(cmake)} projects plain CMake builds, `mud build` builds {len(both)}.", "",
            "| | Count | Projects |", "|---|---:|---|",
            f"| plain CMake and `mud build` | {len(both)} | {names(both)} |",
            f"| plain CMake, not `mud build` | {len(only)} | {names(only)} |",
            f"| `mud build`, not plain CMake | {len(mud)} | {names(mud)} |",
            f"| `mud build` after adds, not plain CMake | {len(adds)} | {names(adds)} |",
            f"| neither | {len(compared) - len(cmake) - len(mud) - len(adds)} | "
            f"{names([r for r in compared if r not in cmake and r not in mud and r not in adds])} |",
            f"| built, and a second `mud build` does not | {len(second)} | {names(second)} |",
            ""]


def summary(results: list[dict]) -> str:
    lines = []
    for system in SYSTEMS:
        here = [r for r in results if r["system"] == system and r["status"] != "unsupported"]
        if not here:
            continue
        skipped = [r for r in results if r["system"] == system and r["status"] == "unsupported"]
        groups = {}
        for r in here:
            groups.setdefault(outcome(r), []).append(r)
        lines.append(f"### {system}: {sum(r['status'] == 'built' for r in here)} / {len(here)} build")
        lines.append("")
        lines += comparison(here)
        lines.append("| Outcome | Count | Projects |")
        lines.append("|---|---:|---|")
        for key in ("builds with no manifest", "builds with options", "builds after adds"):
            rs = groups.get(key, [])
            label = key
            if key == "builds after adds" and rs:
                label += f" ({sum(len(r['adds']) for r in rs)} adds)"
            names = ", ".join(r["name"] + (f" (+{len(r['adds'])})" if r["adds"] else "")
                              for r in rs)
            lines.append(f"| {label} | {len(rs)} | {names} |")
        failed = groups.get("fails", [])
        for cls, label in CLASSES.items():
            rs = [r for r in failed if r["class"] == cls]
            if rs:
                lines.append(f"| fails: {label} | {len(rs)} | {', '.join(r['name'] for r in rs)} |")
        if skipped:
            lines.append(f"| not supported, skipped | {len(skipped)} | "
                         f"{', '.join(r['name'] for r in skipped)} |")
        lines.append("")
    return "\n".join(lines)


def test_cell(test: dict) -> str:
    return test["result"] + (f" {test['passed']}/{test['total']}" if "passed" in test else
                             f" ({test['total']})" if "total" in test else "")


def table(results: list[dict]) -> str:
    rows = ["| Project | Ref | System | Plain CMake | Outcome | Adds | Build | Again | Test | Run "
            "| Class | First error | Plain CMake's error |",
            "|---|---|---|---|---|---|---:|---:|---|---|---|---|---|"]
    order = {s: i for i, s in enumerate(SYSTEMS)}
    for r in sorted(results, key=lambda r: (r["name"].lower(), order[r["system"]])):
        if r["status"] == "unsupported":
            continue
        test_text = test_cell(r["test"])
        with_cmake = (r.get("control") or {}).get("test")
        if with_cmake:
            test_text += f"; plain CMake {test_cell(with_cmake)}"
        run_ = r["run"]
        run_text = run_["result"] + (f" (exit {run_['exit']})" if run_.get("exit") not in (None, 0)
                                     else "")
        cls = f"{CLASSES[r['class']]}: {r['detail']}" if r["class"] else ""
        control = r.get("control") or {}
        rows.append("| " + " | ".join(cell(x) for x in (
            r["name"], r["ref"] or "", r["system"],
            " ".join(filter(None, (control.get("result"), seconds(control.get("seconds"))))),
            outcome(r), ", ".join(r["adds"]),
            seconds(r["build_s"] if r["status"] == "built" else r["total_s"]),
            (seconds(r["rebuild_s"]) or r.get("rebuild", ""))
            + (f"; plain CMake {seconds(control['rebuild_s'])}" if control.get("rebuild_s") else ""),
            test_text if r["status"] == "built" else "",
            run_text if r["status"] == "built" else "", cls,
            (r["first_error"] or "")[:300], control.get("first_error", "")[:300])) + " |")
    return "\n".join(rows)


def write_reports(results: list[dict], out: Path) -> str:
    out.mkdir(parents=True, exist_ok=True)
    (out / "results.json").write_text(json.dumps(results, indent=1) + "\n", encoding="utf-8")
    text = "## Summary\n\n" + summary(results) + "\n## Results\n\n" + table(results) + "\n"
    (out / "results.md").write_text(text, encoding="utf-8")
    return text


def merge(folders: list[Path]) -> list[dict]:
    """Every result under the folders, failures classified again from their logs, so that a
    better classifier applies to earlier runs."""
    names = index_names()
    results = {}
    for folder in folders:
        for path in sorted(folder.rglob("*.json")):
            if path.name == "results.json":
                continue
            r = json.loads(path.read_text(encoding="utf-8"))
            if not (isinstance(r, dict) and "system" in r):
                continue
            log = path.parent / "logs" / f"{r['name']}-{r['system']}.log"
            if r["status"] == "failed" and r["class"] not in ("timeout", "runner") and \
                    log.exists() and not r["detail"].startswith("`mud add"):
                r.update(classify(last_build(read(log)), r["system"], names))
            results[(r["name"], r["system"])] = r  # a later folder (a rerun) wins
    return list(results.values())


def last_build(text: str) -> str:
    """The output of the last `mud build` of a log."""
    starts = [m.start() for m in re.finditer(r"^\$ \S*mud(\.exe)? build", text, re.M)]
    return text[starts[-1]:] if starts else text


# ---------------------------------------------------------------------------------------------


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("names", nargs="*")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--plan", action="store_true")
    ap.add_argument("--merge", nargs="+", type=Path)
    ap.add_argument("--only", default="")
    ap.add_argument("--system", choices=SYSTEMS)
    ap.add_argument("--systems", default="linux,macos,windows")
    ap.add_argument("--shards", type=int, default=6)
    ap.add_argument("--isolated", action="store_true",
                    help="no plain CMake; a mud.toml that takes nothing from the machine")
    ap.add_argument("--moves", action="store_true", help="--plan for moved.py --every")
    ap.add_argument("--macos-image", default="", help="the same for macOS")
    ap.add_argument("--windows-image", default="windows-latest",
                    help="the runner of the Windows jobs of --plan")
    ap.add_argument("--mud")
    ap.add_argument("--work", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--file", type=Path, default=HERE / "projects.toml")
    args = ap.parse_args()
    projects = load_projects(args.file)

    if args.list:
        for p in select(projects, args.only):
            if not args.system or args.system in p["systems"]:
                print(p["name"])
        return 0
    if args.plan:
        systems = [s.strip() for s in args.systems.split(",") if s.strip()]
        unknown = set(systems) - set(SYSTEMS)
        if unknown or not systems:
            raise SystemExit(f"unknown or no systems: {sorted(unknown)}")
        print(json.dumps({"include": plan(select(projects, args.only), systems, args.shards,
                                           not args.isolated, args.windows_image,
                                           args.moves, args.macos_image)}))
        return 0
    if args.merge:
        if not args.out:
            raise SystemExit("--merge needs --out")
        print(write_reports(merge(args.merge), args.out))
        return 0

    if not (args.mud and args.system and args.work and args.out and args.names):
        ap.error("building needs --mud, --system, --work, --out and project names")
    mud = str(Path(args.mud).resolve())
    args.work.mkdir(parents=True, exist_ok=True)
    args.out.mkdir(parents=True, exist_ok=True)
    names = index_names()
    results = []
    for project in select(projects, ",".join(args.names)):
        try:
            r = sweep_one(project, args.system, mud, args.work.resolve(), args.out, names,
                          args.isolated)
        except Exception as exc:  # one broken project must not lose the others' results
            r = {"name": project["name"], "system": args.system, "from": project["from"],
                 "size": project["size"], "repo": project["repo"],
                 "ref": project.get("tag") or project.get("rev"), "status": "failed",
                 "options": bool(project.get("options")), "adds": [], "attempts": [],
                 "clone_s": None, "build_s": None, "total_s": None, "rebuild_s": None,
                 "test": {"result": "not run"}, "run": {"result": "not run"},
                 "class": "runner", "detail": f"sweep error: {exc!r}", "first_error": "",
                 "mud_error": "", "isolated": args.isolated, "control": None, "bare": False}
        (args.out / f"{project['name']}-{args.system}.json").write_text(
            json.dumps(r, indent=1) + "\n", encoding="utf-8")
        log = args.out / "logs" / f"{project['name']}-{args.system}.log"
        if log.exists() and log.stat().st_size > 4_000_000:
            data = log.read_bytes()
            log.write_bytes(data[:1_000_000] + b"\n[...]\n" + data[-3_000_000:])
        results.append(r)
    print(write_reports(results, args.out / "summary"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
