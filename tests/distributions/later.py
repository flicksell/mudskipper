#!/usr/bin/env python3
"""What a user does after the first steps, in containers of further Linux distributions.

    tests/distributions/later.py --dist <folder> --out <folder> <system>...

The systems are releases older and newer than those of run.py, two that use musl, and one whose
compiler is older than C++20. On each: a project that grows (several libraries, tests, a second
program, a release build, an update, a library less), that is renamed, moved, reached by a link,
checked out as a worktree and given to another user; other shells and environments; shared
libraries; other compilers; a build for another system. run.py holds how a machine is driven."""

import dataclasses
import sys

import run
from run import FMT, Machine, System


@dataclasses.dataclass
class Release(System):
    setup: str = ""  # what its user installs: a compiler, git and curl, by its package manager
    clang: str = ""  # Clang beside the default compiler, with libc++ where the system has it
    asan: str = ""  # what AddressSanitizer needs beside the compiler, as docs/troubleshooting.md says
    extras: bool = False  # other shells, a German locale and a cross compiler
    cpp20: bool = True


APT = "apt-get update -qq; DEBIAN_FRONTEND=noninteractive apt-get -y -qq install "
RELEASES = {
    "ubuntu-2004": Release("ubuntu:20.04", "", "", setup=APT + "build-essential git curl", clang=APT + "clang libc++-dev libc++abi-dev"),
    "ubuntu-2604": Release("ubuntu:26.04", "", "", setup=APT + "build-essential git curl", clang=APT + "clang libc++-dev libc++abi-dev",
                           extras=True),
    "ubuntu-devel": Release("ubuntu:devel", "", "", setup=APT + "build-essential git curl", clang=APT + "clang libc++-dev libc++abi-dev"),
    "fedora-42": Release("fedora:42", "", "", setup="dnf -y -q install gcc-c++ git", clang="dnf -y -q install clang libcxx-devel",
                         asan="dnf -y -q install libasan libubsan"),
    "fedora-rawhide": Release("fedora:rawhide", "", "", setup="dnf -y -q install gcc-c++ git",
                              clang="dnf -y -q install clang libcxx-devel", asan="dnf -y -q install libasan libubsan"),
    "amazon-2": Release("amazonlinux:2", "", "", setup="yum -y -q install tar gzip", cpp20=False),
    "void-musl": Release("ghcr.io/void-linux/void-musl-full", "", "",
                         setup="xbps-install -Syu xbps > /dev/null; xbps-install -Syu > /dev/null; "
                               "xbps-install -y base-devel git curl cmake ninja > /dev/null"),
    "chimera": Release("chimeralinux/chimera", "", "", setup="apk --no-cache add base-devel clang git curl cmake ninja > /dev/null; "
                                                                       "apk --no-cache add gtar libarchive-progs > /dev/null; command -v tar || "
                                                                       "ln -s $(command -v bsdtar || command -v gtar) /usr/bin/tar"),
}

ISOLATED = r"Finished dev in [\d.]+s, isolated"
WORKS = r"(Building|Configuring|Fetching) "
# Variables that the start-up files of Homebrew, Conda, Spack, Nix and ROS set.
PROFILE = {
    "CMAKE_PREFIX_PATH": "/home/linuxbrew/.linuxbrew:/opt/ros/jazzy:/opt/spack/view", "CONDA_PREFIX": "/opt/conda",
    "PKG_CONFIG_PATH": "/home/linuxbrew/.linuxbrew/lib/pkgconfig", "CPATH": "/opt/spack/view/include",
    "LIBRARY_PATH": "/opt/spack/view/lib", "LD_LIBRARY_PATH": "/opt/ros/jazzy/lib:/opt/conda/lib",
    "CFLAGS": "-march=nocona -DNDEBUG", "CXXFLAGS": "-fvisibility-inlines-hidden -DFMT_VERSION=1", "LDFLAGS": "-L/opt/conda/lib",
    "NIX_CFLAGS_COMPILE": "-isystem /nix/store/x/include", "AMENT_PREFIX_PATH": "/opt/ros/jazzy", "ROS_DISTRO": "jazzy",
    "PYTHONPATH": "/opt/ros/jazzy/lib/python3.12/site-packages", "CMAKE_GENERATOR": "Unix Makefiles",
    "CMAKE_CXX_COMPILER_LAUNCHER": "ccache",
}
ASAN = """if(MUD_PROFILE STREQUAL "dev")
  foreach(target IN LISTS MUD_BINS MUD_TESTS)
    target_compile_options(${target} PRIVATE -fsanitize=address)
    target_link_options(${target} PRIVATE -fsanitize=address)
  endforeach()
endif()
"""


# A library built by its configure script, which tries the C++ compiler with the flag of the project's
# C++20: GCC 9 knows it as -std=c++2a alone.
LIBEV = """#include <cstdio>
#include <ev.h>
int main() { std::printf("libev %d\\n", ev_version_major()); }
"""


def put(path, text):
    return f"cat > '{path}' <<'END'\n{text}END\n"
ASKS = """cmake_minimum_required(VERSION 3.20)
project(asks VERSION 1.0 LANGUAGES CXX)
find_package(Python3 QUIET COMPONENTS Interpreter)
add_library(asks src/asks.cpp)
target_compile_definitions(asks PRIVATE PY=$<BOOL:${Python3_FOUND}>)
install(TARGETS asks EXPORT asksTargets)
install(EXPORT asksTargets FILE asksConfig.cmake NAMESPACE asks:: DESTINATION lib/cmake/asks)
"""


NEEDS = """cmake_minimum_required(VERSION 3.20)
project(needs LANGUAGES CXX)
find_package(Python3 REQUIRED)
add_library(needs needs.cpp)
install(TARGETS needs EXPORT needsConfig)
install(EXPORT needsConfig NAMESPACE needs:: DESTINATION lib/cmake/needs)
"""


class Later(Machine):
    def play(self):
        system = self.system
        code, out = self.docker("run", "-d", "--name", self.box, "-v", f"{run.REPO}:/work:ro", "-v", f"{self.dist}:/dist:ro",
                                system.image, "sleep", "7200")
        if code:
            self.note("start the container", False, out.strip()[-200:])
            return
        self.run("cat /etc/os-release | head -4; ldd --version 2>&1 | head -2", root=True)
        self.run("mkdir -p /home/user && chown 1000:1000 /home/user", root=True)
        _, said = self.step("bare: mud doctor", "/dist/bin/mud doctor", "fail", code=1, env={"HOME": "/tmp/bare"})
        if self.name == "amazon-2":  # no one of the documented commands is for it
            self.run("cat /etc/os-release; command -v dnf yum", root=True)
            advice = [line.strip() for line in run.ADVICE.findall(said)]
            self.note("its advice is yum's", len(advice) > 1 and all(" yum " in line for line in advice), "; ".join(advice))
            for line in advice:
                self.step(f"what it says: {line}", line, root=True)
        if not self.step("a compiler, git and curl", system.setup, root=True)[0]:
            return
        self.run("c++ --version | head -1; git --version; curl --version | head -1; cmake --version; ninja --version")
        self.step("install mud", "curl -fsSL file:///work/install.sh | sh", "installed mud", env={"MUD_DOWNLOAD_URL": "file:///dist"})
        self.step("mud doctor", "mud doctor", "ok    compiler" if system.cpp20 else "older than 8", "(?m)^(warn|fail)" if system.cpp20 else None)
        if not system.cpp20:
            self.old_compiler()
            return
        self.grow()
        self.move()
        self.environments()
        self.workspace()
        self.shared()
        self.compilers()
        if system.extras:
            self.extras()

    def old_compiler(self):
        """What mud says when the compiler is older than the project's standard, and what helps."""
        self.step("a new project, C++20", "mud new fresh && cd fresh && mud run", r"C\+\+20", code=1)
        self.step("with cpp = 17", "cd fresh && sed -i.bak 's/^cpp = .*/cpp = 17/' mud.toml && mud run", "Hello from fresh!")
        self.step("with fmt", f"cd fresh && mud add fmt && {put('src/main.cpp', FMT)}mud run", r"fmt \d+")
        self.step("cpp = 23", "cd fresh && sed -i.bak 's/^cpp = .*/cpp = 23/' mud.toml && mud build -v", r"asks for C\+\+23", code=1)
        self.step("cpp = 23 without a library", "cd fresh && mud remove fmt && mud build", r"asks for C\+\+23", code=1)

    def grow(self):
        self.step("five libraries", "mud new orchard && cd orchard && mud add fmt nlohmann-json zlib sqlite3 && mud add doctest --dev && "
                  "cp -R /work/tests/distributions/orchard/. . && mud run --bin orchard", r"(?s)Gala.*sqlite (\S+) / \1, zlib (\S+) / \2")
        self.step("nothing to do", "cd orchard && mud run --bin orchard", "Gala", WORKS)
        self.step("tests", "cd orchard && mud test", "100% tests passed")
        self.step("a second program", "cd orchard && mud run --bin report -- a 'b c'", r"\[a\]\[b c\] report", code=7)
        self.step("release", "cd orchard && mud build --release && .mud/build/release/bin/orchard", "Gala")
        self.step("mud update", "cd orchard && mud update", "Updating nothing")
        self.step("a library less", "cd orchard && mud remove nlohmann-json && mud build", "mud add nlohmann-json", code=1)
        self.step("and back", "cd orchard && mud add nlohmann-json && mud build", "Finished")
        self.run("echo 'int main() {}' > /tmp/flag.cpp && c++ -std=c++20 -o /tmp/flag /tmp/flag.cpp")
        if self.run("command -v make")[0] == 0:  # Chimera has none of that name
            self.step("a library with a configure script", "mud new loop && cd loop && mud add libev && " +
                      put("src/main.cpp", LIBEV) + "mud run", r"libev \d")
        self.step("two files that differ in case", "mud new cases && cd cases && echo 'int a() { return 1; }' > src/Util.cpp && "
                  "echo 'int b() { return 2; }' > src/util.cpp && "
                  "echo 'int a(); int b(); int main() { return a() + b() - 3; }' > src/main.cpp && mud run", ISOLATED)
        self.step("a program that crashes", "mud new crash && cd crash && "
                  "echo 'int main() { int* volatile p = nullptr; return *p; }' > src/main.cpp && mud run", "SIGSEGV", code=139)

    def move(self):
        name = "Obst Garten Käse"
        self.step("renamed", f"mv orchard '{name}' && cd '{name}' && mud run --bin orchard", "Gala", r"\.o'")
        self.step("renamed: nothing to do", f"cd '{name}' && mud run --bin orchard", "Gala", WORKS)
        self.step("in LANG=C", f"cd '{name}' && touch src/main.cpp && mud run --bin orchard", "Gala", env={"LANG": "C", "LC_ALL": "C"})
        self.step("through a link", f"ln -s '{name}' link && cd link && mud run --bin orchard", "Gala")
        self.step("a worktree", f"cd '{name}' && git init -q . && git add -A && git -c user.name=u -c user.email=u@example.com commit -qm x && "
                  "git worktree add -q ../tree && cd ../tree && mud run --bin orchard && git status --short", "Gala", r"\?\?")
        self.run("mkdir -p /home/other && cp -R '/home/user/Obst Garten Käse' /home/other/copy && chown -R 1001:1001 /home/other", root=True)
        self.other("a colleague's copy", 1001, "/home/other", "cd ~/copy && mud run --bin orchard", "Gala")

    def environments(self):
        self.run("mud new plain && cd plain && mud add fmt && " + put("src/main.cpp", FMT) + "mud run")
        here = {"cwd": "/home/user/plain"}
        works = r"fmt 12"
        self.step("variables of other tools", "mud run", works, WORKS, env=PROFILE, **here)
        self.step("variables of other tools, a new library", "mud add yyjson && mud run && mud remove yyjson", works, env=PROFILE, **here)
        # Its own warnings as errors stop on the <math.h> of musl with Clang.
        self.step("cjson without its developers' flags", "mud new json && cd json && mud add cjson && sed -i.bak "
                  "'s/^cjson.*/cjson = { version = \"1.7.19\", options = { ENABLE_CUSTOM_COMPILER_FLAGS = false } }/' mud.toml && mud run",
                  "Hello from json!")
        self.step("env -i", "env -i PATH=/usr/bin:/bin HOME=$HOME $(command -v mud) run", works, **here)
        self.step("env -i without HOME", "env -i PATH=/usr/bin:/bin $(command -v mud) run", "MUD_HOME", code=1, **here)
        self.step("a login shell", "command -v bash > /dev/null || exec mud run; bash --noprofile --login -c '$HOME/.local/bin/mud run'", works, **here)
        self.step("a locale that is not there", "touch src/main.cpp; mud run", works, env={"LANG": "xx_XX.UTF-8", "LC_ALL": "xx_XX.UTF-8"}, **here)
        self.step("CC with a launcher", "CC='ccache cc' CXX='ccache c++' mud run", "script", code=1, **here)
        self.run("mkdir -p /opt/stale && for p in cc c++ gcc g++ clang clang++; do printf '#!/bin/sh\\necho \"ccache: error: Failed to "
                 "create directory /old/.ccache\" >&2\\nexit 1\\n' > /opt/stale/$p; chmod +x /opt/stale/$p; done", root=True)
        self.step("a stale wrapper first on PATH", "PATH=/opt/stale:$PATH; mud run", "/opt/stale/", code=1, **here)
        self.run("mkdir -p /tmp/nobody && chown 65534:65534 /tmp/nobody", root=True)
        self.other("nobody", 65534, "/tmp/nobody", "cd ~ && mud new mine && cd mine && mud run", "Hello from mine!")
        self.step("a project that cannot be written", "mud build && chmod -R a-w . && mud run", "writable", code=1, **here)
        self.step("and one never built", "chmod -R u+w . && mud clean && chmod -R a-w . && mud run", "writable", code=1, **here)
        self.run("chmod -R u+w .", **here)

    def other(self, name, uid, home, script, holds):
        """A step of another user than the one whose mud it is."""
        code, out = self.docker("exec", "-u", f"{uid}:{uid}", "-e", f"HOME={home}", "-e", "NO_COLOR=1", self.box, "sh", "-c",
                                "PATH=$PATH:/home/user/.local/bin; " + script)
        self.write(f"\n=== {name}\n$ {script}\n{out}[exit {code}]\n")
        self.note(name, code == 0 and holds in out, "" if code == 0 else f"exit {code}")

    def workspace(self):
        self.step("a workspace", "mkdir ws && cd ws && printf '[workspace]\\nmembers = [\"greet\", \"apps/*\"]\\n' > mud.toml && "
                  "mud new greet --lib && mkdir apps && cd apps && mud new teller && cd teller && mud add greet fmt && cd ../.. && "
                  "printf '#include <fmt/core.h>\\n#include <greet/greet.hpp>\\nint main() { fmt::print(\"sum {}\\\\n\", greet::add(2, 3)); }\\n' "
                  "> apps/teller/src/main.cpp && mud build && mud test && mud run -p teller", "sum 5")
        self.step("a member's folder renamed", "cd ws && mv apps/teller apps/cashier && mud run -p teller", "sum 5")

    def shared(self):
        entry = 's/^fmt.*/fmt = { version = "12.2.1", options = { BUILD_SHARED_LIBS = true } }/'
        self.step("a shared library", f"mud new sharer && cd sharer && mud add fmt && sed -i.bak '{entry}' mud.toml && " + put("src/main.cpp", FMT) +
                  "mud run && ldd .mud/build/dev/bin/sharer", r"libfmt\.so")
        self.step("by hand from another folder", "cd / && /home/user/sharer/.mud/build/dev/bin/sharer", "fmt 12")
        self.step("by hand after the move", "mv sharer 'moved sharer' && 'moved sharer/.mud/build/dev/bin/sharer'", "fmt 12")
        self.step("mud run after the move", "cd 'moved sharer' && mud run", "fmt 12")

    def compilers(self):
        system = self.system
        if self.name == "void-musl":  # whose GCC has no sanitizers
            return
        written = "mud new asan && cd asan && " + put("build.cmake", ASAN) + "mud run"
        self.step("AddressSanitizer", written, "cannot find.*asan" if system.asan else "Hello from asan!", code=1 if system.asan else 0)
        if system.asan:
            self.step("what the documents say to install", system.asan, root=True)
            self.step("AddressSanitizer, installed", "cd asan && mud run", "Hello from asan!")
        self.step("AddressSanitizer finds", "cd asan && echo 'int main(int c, char**) { int* p = new int[1]; delete[] p; return p[c - 1]; }' "
                  "> src/main.cpp && mud run", "heap-use-after-free", code=1)
        self.step("cpp = 26", "mud new next && cd next && sed -i.bak 's/^cpp = .*/cpp = 26/' mud.toml && mud run; true", r"C\+\+26|Hello")
        if not system.clang:
            return
        # Clang brings Python on the systems that lack it: that is no reason to build a library again
        # that never asks for one (store.md, "Libraries of the machine").
        self.run("mkdir -p asks/src && cd asks && " + put("CMakeLists.txt", ASKS) + "echo 'int asks() { return PY; }' > src/asks.cpp")
        self.step("a library that asks for Python", "cd plain && mud add asks --path ../asks && mud run", "fmt 12")
        had = self.run("test -x /usr/bin/python3")[0] == 0
        if not had:
            self.run("mkdir -p needs && cd needs && echo 'int needs() { return 0; }' > needs.cpp && " + put("CMakeLists.txt", NEEDS))
            self.step("a library that needs Python", "mud new nopython && cd nopython && mud add needs --path ../needs && mud build",
                      r"(?s)`needs` needs `python3`, which is not installed.*install .?python3", code=1)
        self.run(system.clang, root=True)
        has = self.run("test -x /usr/bin/python3")[0] == 0
        here = {"cwd": "/home/user/plain"}
        self.step("the default compiler, with Clang beside it", "mud run",
                  "(?s)Building asks.*fmt 12" if has and not had else "fmt 12", "Building fmt", **here)
        self.run("mud remove asks", **here)
        self.step("Clang", "CC=clang CXX=clang++ mud run", "(?s)Using Clang .* in place of GNU.*fmt 12", **here)
        self.step("and the default again", "mud run", "(?s)Using GNU .* in place of Clang.*fmt 12", "Building fmt", **here)
        self.step("another compiler first on PATH", "mkdir -p ~/newer && ln -s $(command -v clang) ~/newer/cc && "
                  "ln -s $(command -v clang++) ~/newer/c++ && PATH=$HOME/newer:$PATH && mud run",
                  "(?s)Using Clang .* in place of GNU.*fmt 12", "Building fmt", **here)
        self.step("and no more", "mud run", "(?s)Using GNU .* in place of Clang.*fmt 12", "Building fmt", **here)
        self.step("libc++", "mkdir -p ~/tools && printf '#!/bin/sh\\nexec clang++ -stdlib=libc++ \"$@\"\\n' > ~/tools/clang-libcxx && "
                  "chmod +x ~/tools/clang-libcxx && CC=clang CXX=$HOME/tools/clang-libcxx mud run && "
                  "ldd .mud/build/dev/bin/plain", r"(?s)fmt 12.*libc\+\+", **here)
        self.step("CXX alone", "unset CC; CXX=clang++ mud run", "fmt 12", **here)

    def extras(self):
        self.run(APT + "zsh fish locales gcc-$(gcc -dumpversion)-locales language-pack-de g++-aarch64-linux-gnu qemu-user", root=True)
        here = {"cwd": "/home/user/plain"}
        self.step("zsh", "zsh -f -c 'autoload -U compinit; compinit -u; source <(mud completions zsh) && mud run'", "fmt 12", **here)
        self.step("fish", "fish --no-config -c 'mud completions fish | source; and complete -C \"mud b\"; and mud run'", "(?s)build.*fmt 12", **here)
        german = {"LANG": "de_DE.UTF-8", "LC_ALL": "de_DE.UTF-8"}
        self.step("German: a library less", "mud new deutsch && cd deutsch && " + put("src/main.cpp", FMT) + "mud run",
                  "mud add fmt", code=1, env=german)
        self.step("German: with it", "cd deutsch && mud add fmt && mud run", "fmt 12", env=german)
        self.cross()

    def cross(self):
        """The toolchain file of docs/cross-compile.md, for the processor that this one is not."""
        page = (run.REPO / "docs" / "cross-platform.md").read_text(encoding="utf-8")
        text = page.split("# cmake/arm64.cmake\n", 1)[1].split("```", 1)[0]
        self.step("for arm64", "mud new far && cd far && mud add fmt zlib && mkdir cmake && " + put("cmake/arm64.cmake", text) +
                  put("src/main.cpp", FMT) + "mud build --toolchain cmake/arm64.cmake && od -An -tx1 -j18 -N2 .mud/targets/arm64/build/dev/bin/far",
                  r"(?s)for Linux arm64.*b7 00")
        self.step("for arm64: mud run without an emulator", "cd far && mud run --toolchain cmake/arm64.cmake", "", code=1)
        self.step("for arm64: with one", "cd far && echo 'set(CMAKE_CROSSCOMPILING_EMULATOR \"qemu-aarch64;-L;/usr/aarch64-linux-gnu\")' "
                  ">> cmake/arm64.cmake && mud run --toolchain cmake/arm64.cmake && mud run", r"(?s)fmt 12.*fmt 12")


if __name__ == "__main__":
    run.SYSTEMS.clear()
    run.SYSTEMS.update(RELEASES)
    run.Machine = Later
    sys.exit(run.main())
