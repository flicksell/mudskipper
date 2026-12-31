#!/usr/bin/env python3
"""The first steps of a user, in containers of Linux distributions.

    tests/distributions/run.py --dist <folder> --out <folder> <system>...

Each system gets what docs/platforms.md tells its user to install and nothing more, then mud from
the archive in --dist (by install.sh; without --dist, the newest release), then a new project, a
library of each kind of recipe, and an existing CMake project that uses the distribution's own
libraries. Where mud says that something is missing, the command it gives is run as it is written:
a command that does not help is a failure. Every system's transcript goes into --out.

Runs on a machine with Docker; .github/workflows/distributions.yml is where."""

import argparse
import concurrent.futures
import dataclasses
import os
import pathlib
import re
import subprocess
import sys
import time
import tomllib

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parents[1]


@dataclasses.dataclass
class System:
    image: str
    row: str  # of the table in docs/platforms.md, or empty: `line` as it is
    dev: str  # what the existing project needs, which is the test's and not mud's
    line: str = ""
    ccache: str = ""  # the folder of the distribution's ccache links
    ccache_line: str = ""
    read_only: bool = False
    window: bool = True  # install what the page of glfw says; else the packages mud asks for
    more: str = ""  # documented for the packages that mud's advice may name
    lacks: tuple = ()  # what mud's advice can name and no repository of the system has
    old_meson: str = ""  # installs the distribution's Meson, where that is too old for the library


DEB = "sudo apt install zlib1g-dev libexpat1-dev pkg-config"
RPM = "sudo dnf install zlib-devel expat-devel pkgconf-pkg-config"
SYSTEMS = {
    "fedora": System("fedora:latest", "Fedora", RPM,
                     ccache="/usr/lib64/ccache", ccache_line="sudo dnf install ccache"),
    "debian": System("debian:stable", "Debian", DEB, read_only=True,
                     ccache="/usr/lib/ccache", ccache_line="sudo apt install ccache"),
    "debian-old": System("debian:oldstable", "Debian", DEB, window=False,
                         old_meson="sudo apt install meson"),
    "arch": System("archlinux:latest", "Arch", "sudo pacman -S --needed zlib expat pkgconf",
                   ccache="/usr/lib/ccache/bin", ccache_line="sudo pacman -S ccache"),
    "opensuse": System("opensuse/tumbleweed", "openSUSE",
                       "sudo zypper install zlib-devel libexpat-devel pkgconf-pkg-config"),
    "rocky": System("rockylinux:9", "Rocky", RPM,
                    more="sudo dnf install dnf-plugins-core && sudo dnf config-manager --set-enabled crb",
                    lacks=("mercurial",), old_meson="sudo dnf install meson"),
    "alpine": System("alpine:latest", "Alpine", "apk add zlib-dev expat-dev pkgconf"),
    "nix": System("nixos/nix", "NixOS", "", window=False),
    "gcc-image": System("gcc:latest", "", DEB, line="sudo apt install git curl"),
    "clang-image": System("silkeh/clang:latest", "", DEB, line="sudo apt install git curl"),
}

# `sudo` as in the documents and in mud's advice, for a container that asks nobody anything.
SUDO = r"""
sudo() {
  tool=$1; shift
  case $tool in
    apt) apt-get update -qq; DEBIAN_FRONTEND=noninteractive command apt-get -y -qq "$@" ;;
    dnf) command dnf -y -q "$@" ;;
    yum) command yum -y -q "$@" ;;
    zypper) [ -f /tmp/refreshed ] || command zypper --quiet refresh && : > /tmp/refreshed
            command zypper --non-interactive --quiet --no-refresh "$@" ;;
    pacman) command pacman -Syu --noconfirm --noprogressbar > /dev/null; command pacman --noconfirm --noprogressbar --needed "$@" ;;
    apk) command apk --no-cache "$@" ;;
    *) echo "sudo $tool?" >&2; return 1 ;;
  esac
}
apk() { sudo apk "$@"; }
"""

# A command that mud gives, as far as it is one: up to what ends it in a sentence.
ADVICE = re.compile(r"(?:sudo (?:apt|dnf|yum|zypper|pacman)|\bapk add)\b[^`;,()\n]*")

# Whether the distribution has the package $p, by its package manager.
EXISTS = {
    "apt": "apt-get install --simulate -qq $p",
    "dnf": 'test -n "$(dnf -q repoquery --whatprovides $p)"',
    "zypper": "zypper --non-interactive --no-refresh install --dry-run $p",
    "pacman": "pacman -Sp $p",
    "apk": "apk add --simulate $p",
}
# Tools that mud names by their own name; the other names are in the two tables of its source.
PLAIN_TOOLS = ["bison", "curl", "doxygen", "flex", "git", "gperf", "m4", "make", "meson", "nasm", "perl", "python3"]

FMT = '#include <fmt/core.h>\nint main() { fmt::print("fmt {}\\n", FMT_VERSION); }\n'
EV = '#include <cstdio>\n#include <ev.h>\nint main() { std::printf("libev %d\\n", ev_version_major()); }\n'
PIXMAN = '#include <cstdio>\n#include <pixman.h>\nint main() { std::printf("pixman %s\\n", pixman_version_string()); }\n'
GLFW = '#include <cstdio>\n#include <GLFW/glfw3.h>\nint main() { std::printf("glfw %s\\n", glfwGetVersionString()); }\n'


def documented(row):
    """The command that the page gives for a system."""
    for line in (REPO / "docs" / "platforms.md").read_text(encoding="utf-8").splitlines():
        cells = [cell.strip() for cell in line.strip("|").split("|")]
        if line.startswith("|") and row in cells[0] and len(cells) > 1 and cells[1].startswith("`"):
            return cells[1].strip("`")
    raise SystemExit(f"docs/platforms.md has no command for {row}")


# What the notes of glfw in the index say for the managers that `install-first` has no key for.
WINDOW_PACKAGES = {
    "zypper": "libX11-devel libXext-devel libXrandr-devel libXinerama-devel libXcursor-devel libXi-devel "
              "wayland-devel libxkbcommon-devel Mesa-libGL-devel libglvnd-devel",
    "apk": "libx11-dev libxext-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev wayland-dev "
           "libxkbcommon-dev mesa-dev",
}


def for_windows(manager):
    """The command that installs what a program with a window needs, from the page of glfw."""
    entry = tomllib.loads((REPO / "index" / "libraries" / "glfw" / "library.toml").read_text(encoding="utf-8"))
    packages = {**WINDOW_PACKAGES, **entry["install-first"]}[manager]
    return f"sudo {manager} {'-S' if manager == 'pacman' else 'add' if manager == 'apk' else 'install'} {packages}"


def advised(manager):
    """Every package that mud's advice can name for a package manager."""
    column = list(EXISTS).index(manager)
    names = set(PLAIN_TOOLS)
    for source, table in (("discovery.cpp", "system_package_names[]"), ("backends.cpp", "tool_packages[]")):
        text = (REPO / "src" / "deps" / source).read_text(encoding="utf-8").split(table, 1)[1].split("\n};", 1)[0]
        rows = re.findall(r"\{((?:\s*\"[\w.+-]+\",?){5})\s*\}", text)
        if len(rows) < 5:
            raise SystemExit(f"cannot read {table} of {source}")
        names |= {re.findall(r'"([^"]+)"', row)[column] for row in rows}
    return sorted(names)


class Machine:
    def __init__(self, name, dist, out):
        self.name, self.system, self.dist = name, SYSTEMS[name], dist
        self.box = f"mud-{name}-{os.getpid()}"
        self.log = open(out / f"{name}.txt", "w", encoding="utf-8")
        self.results = []  # (step, passed, note)
        self.nix = ""

    def write(self, text):
        self.log.write(text)
        self.log.flush()

    def docker(self, *args, timeout=900):
        try:
            res = subprocess.run(["docker", *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                 text=True, errors="replace", timeout=timeout)
            return res.returncode, res.stdout
        except subprocess.TimeoutExpired as late:
            return 124, f"{late.output or ''}\n(no end after {timeout} s)\n"

    def run(self, script, root=False, cwd=None, env=None):
        """Runs `script` in the machine: as root, or as a user the system has no entry for, as a
        CI service does it. On Nix always as root, in the shell of the documented line."""
        root = root or bool(self.nix)
        cwd = cwd or ("/root" if self.nix else None)
        home = "/root" if root else "/home/user"
        given = {"HOME": home, "NO_COLOR": "1", **(env or {})}
        args = ["exec", "-w", cwd or ("/" if root else home), "-u", "0:0" if root else "1000:1000"]
        for key, value in given.items():
            args += ["-e", f"{key}={value}"]
        path = "" if "PATH" in (env or {}) else f'export PATH="{home}/.local/bin:/home/user/.local/bin:$PATH"\n'
        started = time.monotonic()
        if self.nix:
            code, out = self.docker(*args, self.box, "sh", "-c", f'{self.nix} --run "$0"', path + script)
        else:
            code, out = self.docker(*args, self.box, "sh", "-c", (SUDO if root else "") + path + script)
        shown = "\n".join("  " + line for line in script.strip().splitlines())
        self.write(f"\n{'#' if root else '$'} {shown.strip()}\n{out.rstrip()}\n"
                   f"[exit {code}, {time.monotonic() - started:.0f} s]\n")
        return code, out

    def step(self, name, script, holds="", lacks=None, follow=False, code=0, **how):
        """One step: passes when `script` ends with `code` and its output holds `holds` and none
        of `lacks`. With `follow`, what mud says to install is installed first, then once more."""
        self.write(f"\n=== {name}\n")
        tried = []
        while True:
            got, out = self.run(script, **how)
            advice = [found.strip() for found in ADVICE.findall(out)] if got and follow else []
            advice = [line for line in advice if line not in tried]
            if not advice or len(tried) == 10:
                break
            tried.append(advice[0])
            if self.run(advice[0], root=True)[0]:
                self.note(name, False, f"`{advice[0]}` fails")
                return False, out
        wrong = ""
        if (got != 0) != (code != 0):
            errors = [line for line in out.splitlines() if "error" in line.lower()]
            wrong = f"exit {got}: " + (errors or out.strip().splitlines() or ["no output"])[0][:200]
        elif not re.search(holds, out):
            wrong = f"no `{holds}` in the output"
        elif lacks and re.search(lacks, out):
            wrong = f"`{re.search(lacks, out)[0]}` in the output"
        self.note(name, not wrong, wrong or "; ".join(tried))
        return not wrong, out

    def note(self, name, passed, note=""):
        self.results.append((name, passed, note))
        self.write(f"--- {name}: {'passed' if passed else 'FAILED'} {note}\n")

    def project(self, name, library, source, holds, **how):
        """A new project with one library, run twice: the second time nothing is built."""
        put = f"cat > src/main.cpp <<'END'\n{source}END\n"
        passed, _ = self.step(f"{name}: add and run",
                              f"rm -rf {name} && mud new {name} && cd {name} && mud add {library}\n{put}mud run",
                              holds, **how)
        how.pop("follow", None)
        if passed:
            self.step(f"{name}: a second run", f"cd {name} && mud run", holds,
                      "Building|Configuring|Fetching|Downloading", **how)

    def play(self):
        system = self.system
        mounts = ["-v", f"{REPO}:/work:ro"] + (["-v", f"{self.dist}:/dist:ro"] if self.dist else [])
        code, out = self.docker("run", "-d", "--name", self.box, *mounts, system.image, "sleep", "7200")
        if code:
            self.note("start the container", False, out.strip()[-200:])
            return
        self.run("cat /etc/os-release; uname -m; ldd --version 2>&1 | head -2; "
                 "ls -l /lib64/ld-linux* /lib/ld-* 2>/dev/null; "
                 "for p in cc c++ gcc clang make git curl tar gzip perl python3 pkg-config cmake ninja sudo; do "
                 'printf "%s: " $p; command -v $p || echo; done; env | grep -E "^(CC|CXX|PATH)="', root=True)
        self.run("mkdir -p /home/user && chown 1000:1000 /home/user && mkdir -p /root", root=True)

        line = documented(system.row) if system.row else system.line
        family = re.match(r"(?:sudo )?(\S+)", line)[1]
        if self.dist:  # the machine as it comes, before anything is installed
            nix = self.name == "nix"  # which has no command that installs one package for good
            self.step("bare: mud doctor", "/dist/bin/mud doctor", family if system.row and not nix else "",
                      code=1 if system.row else 0, env={"HOME": "/tmp/bare"})

        if self.name == "nix":
            self.nix = line
            passed, _ = self.step("the documented line", "c++ --version; git --version; curl --version")
        else:
            passed, _ = self.step("the documented line", line, root=True)
        if not passed:
            return
        self.run("c++ --version | head -1; ls -l $(command -v cc) $(command -v c++); git --version; "
                 "curl --version | head -1")

        where = {"MUD_DOWNLOAD_URL": "file:///dist"} if self.dist else {}
        script = ("file:///work/install.sh" if self.dist else
                  "https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh")
        passed, _ = self.step("install mud", f"curl -fsSL {script} | sh", "installed mud", env=where)
        if not passed:
            return
        self.step("mud doctor", "mud doctor", "ok    compiler", "(?m)^(warn|fail)")

        self.step("hello", "mud new hello && cd hello && mud run", "Hello from hello!")
        if system.more:
            self.step("the documented repository", system.more, root=True)
        if family in EXISTS:
            names = " ".join(name for name in advised(family) if name not in system.lacks)
            # All at once where the manager says so when one is missing, else each by itself.
            once = "false" if family == "dnf" else f"p='{names}'; {EXISTS[family]} > /dev/null 2>&1"
            self.step("the packages of mud's advice exist", f"{once} || for p in {names}; do\n"
                      f"{EXISTS[family]} > /dev/null 2>&1 || echo \"none: $p\"\ndone", lacks="none: .*", root=True)
        self.project("with-fmt", "fmt", FMT, r"fmt \d+")
        if not self.nix:  # docs/platforms.md: these do not work there
            self.project("autotools", "libev", EV, r"libev \d+", follow=True)
            if system.old_meson:
                self.run(system.old_meson, root=True)
                self.step("meson: the distribution's is too old", "rm -rf old && mud new old && cd old && "
                          "mud add pixman && mud build", "Using meson .* from the index.*meson is .*, older than", follow=True)
            self.project("meson", "pixman", PIXMAN, r"pixman \d+", follow=True)
            if system.window:
                self.step("the packages for windows", for_windows(family), root=True)
            self.project("window", "glfw", GLFW, r"glfw \d+", follow=True)
        self.existing()

        if not self.nix:
            self.project("as-root", "fmt", FMT, r"fmt \d+", root=True, cwd="/root")
        self.step("a home that cannot be written", "cd /tmp && mkdir -p nohome && cd nohome && mud new away && "
                  "cd away && mud run", "MUD_HOME", code=1, env={"HOME": "/proc/none"})
        if system.ccache:
            self.run(system.ccache_line, root=True)
            path = f"{system.ccache}:/home/user/.local/bin:/usr/bin:/bin"
            self.step("ccache first on PATH", "mud doctor && rm -rf cached && mud new cached && cd cached && "
                      f"mud add fmt\ncat > src/main.cpp <<'END'\n{FMT}END\nmud run", r"fmt \d+", env={"PATH": path})
        if system.read_only:
            self.read_only()

    def existing(self):
        if self.system.dev:
            self.run(self.system.dev, root=True)
        self.run("cp -R /work/tests/distributions/project reader")
        nothing = "Building|Configuring|Fetching"
        here = {"cwd": ("/root" if self.nix else "/home/user") + "/reader"}
        passed, out = self.step("existing: mud build, unchanged", "mud build && mud run", "reader: zlib", **here)
        if not passed:
            return
        machine = re.search(r"reader: .*", out)[0]
        self.step("existing: a second build", "mud build", "Finished", nothing, **here)
        self.step("existing: mud status", "mud status", "(?s)(ZLIB|zlib).*this machine", **here)
        self.step("existing: mud add zlib", "mud add zlib && mud build && mud run", "reader: zlib", **here)
        self.step("existing: zlib is the store's", "mud status", "zlib +mud store", **here)
        self.step("existing: a second build with it", "mud build", "Finished", nothing, **here)
        self.step("existing: mud remove zlib", "mud remove zlib && mud build && mud run", re.escape(machine), **here)
        self.step("existing: a second build without it", "mud build", "Finished", nothing, **here)
        # Isolated but for what is named: the platform's folders and .pc files, by mud's own rules.
        # In the folders of Nix nothing is the platform's, and mud init says that all stays the machine's.
        named = r'from-machine = \["\*"\]' if self.nix else "isolated but for"
        self.step("existing: mud init", "rm -rf ../named && cp -R /work/tests/distributions/project ../named && "
                  "cd ../named && mud init && cat mud.toml && mud build && mud run && mud status",
                  "(?s)" + named + ".*" + re.escape(machine), **here)

    def read_only(self):
        """The same machine with a root that cannot be written, as hardened CI runs containers."""
        image = self.box + "-image"
        self.docker("commit", self.box, image)
        code, out = self.docker(
            "run", "--rm", "--read-only", "--tmpfs", "/tmp:exec,mode=1777", "-u", "1000:1000", "-e", "HOME=/tmp/home",
            image, "sh", "-c", "mkdir -p /tmp/home && cd /tmp/home && /home/user/.local/bin/mud new sealed && "
            f"cd sealed && /home/user/.local/bin/mud add fmt && cat > src/main.cpp <<'END'\n{FMT}END\n"
            "/home/user/.local/bin/mud run")
        self.write(f"\n=== a read-only root\n{out}[exit {code}]\n")
        self.note("a read-only root", code == 0 and "fmt " in out, "" if code == 0 else f"exit {code}")
        self.docker("rmi", "-f", image)


def play(name, dist, out):
    machine = Machine(name, dist, out)
    started = time.monotonic()
    try:
        machine.play()
    except Exception as error:  # one system's trouble is not the others'
        machine.note("the script itself", False, repr(error))
    finally:
        machine.docker("rm", "-f", machine.box)
        machine.log.close()
    return name, machine.results, time.monotonic() - started


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--dist", type=lambda text: pathlib.Path(text).resolve())
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("systems", nargs="+", choices=SYSTEMS)
    options = parser.parse_args()
    options.out.mkdir(parents=True, exist_ok=True)

    failed = False
    summary = []
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        for name, results, seconds in pool.map(lambda name: play(name, options.dist, options.out), options.systems):
            print(f"::group::{name}: transcript")
            print((options.out / f"{name}.txt").read_text(encoding="utf-8").replace("::", ": :"))
            print("::endgroup::")
            bad = [(step, note) for step, passed, note in results if not passed]
            failed = failed or bool(bad) or not results
            summary.append(f"| {name} | {os.uname().machine} | {len(results) - len(bad)} of {len(results)} | "
                           f"{seconds:.0f} s | " + "<br>".join(f"{step}: {note}" for step, note in bad) + " |")
            for step, passed, note in results:
                print(f"{'ok  ' if passed else 'FAIL'} {name}: {step}{': ' + note if note else ''}", flush=True)
    table = "\n".join(["| System | Machine | Steps passed | Took | Failed |", "|---|---|---|---|---|", *summary]) + "\n"
    print(table)
    if "GITHUB_STEP_SUMMARY" in os.environ:
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as page:
            page.write(table)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
