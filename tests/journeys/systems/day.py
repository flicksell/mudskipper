"""One program for three systems: a source file, a definition and a library of each system's own, an icon on
Windows, an Objective-C++ file on a Mac, assembly elsewhere."""

import os
import shutil
import struct

from person import SYSTEM, WINDOWS

TABLES = """
[lib.windows]
sources = ["src/*_win32.cpp"]
links = ["ws2_32", "version"]

[lib.unix]
sources = ["src/*_posix.cpp"]

[lib.linux]
sources = ["src/*_linux.cpp"]

[lib.macos]
links = ["-framework Foundation"]

[build.windows]
defines = ["NOMINMAX", 'SIGNPOST_BUILT_FOR="windows"']

[build.macos]
defines = ['SIGNPOST_BUILT_FOR="macos"']

[build.linux]
defines = ['SIGNPOST_BUILT_FOR="linux"']
"""
SAYS = {"windows": "on windows, with an icon, Signpost for everyone", "linux": "on linux, says uname",
        "macos": "on macos, says Foundation"}[SYSTEM]
OTHER = {"windows": "linux", "linux": "macos", "macos": "windows"}[SYSTEM]
CONSUMER = """cmake_minimum_required(VERSION 3.20)
project(visitor CXX)
find_package(signpost REQUIRED)
add_executable(visitor main.cpp)
target_link_libraries(visitor PRIVATE signpost::signpost)
"""


def icon(size=16):
    """An icon file with one picture of one colour."""
    pixels = b"\x30\x90\xf0\xff" * size * size + b"\0" * (4 * size)
    header = struct.pack("<IiiHHIIiiII", 40, size, 2 * size, 1, 32, 0, len(pixels), 0, 0, 0, 0)
    return (struct.pack("<HHH", 0, 1, 1)
            + struct.pack("<BBBBHHII", size, size, 0, 0, 1, 32, len(header) + len(pixels), 22) + header + pixels)


def manifest(me):
    return (me.cwd / "mud.toml").read_text(encoding="utf-8")


def play(me):
    me.run("mud new signpost")
    me.cd("signpost")
    created = manifest(me)
    me.take("include/signpost/system.hpp", "src/main.cpp", "src/system_win32.cpp", "src/system_posix.cpp",
            "src/system_linux.cpp", "src/system_mac.mm", "src/steps.S", "src/signpost.rc", "tests/system.cpp")
    (me.cwd / "src" / "signpost.ico").write_bytes(icon())

    # Before anything is said of systems.
    me.run("mud build", code=1)
    me.write("mud.toml", created + TABLES)
    me.run("mud run", has=[f"built for {SYSTEM}", SAYS, "it has a name, 3 steps", "without fmt", "isolated"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run --release", has=[f"built for {SYSTEM}", SAYS])
    if WINDOWS:
        me.run("Get-Item .\\.mud\\build\\release\\bin\\signpost.exe | Format-List VersionInfo", has=["Signpost for everyone"])
    me.run("mud run", has=[SAYS], lacks=["Configuring", "Building"])
    me.run("mud status")
    me.run("mud tree", has=["signpost v0.1.0"])

    # Slips.
    for wrong, right in (("[lib.windows]", "[lib.win32]"), ("[build.macos]", "[build.mac]"),
                         ("[lib.unix]", "[lib.posix]")):
        me.write("mud.toml", created + TABLES.replace(wrong, right))
        me.run("mud build", code=2, has=["mud.toml:", right[1:-1].split(".")[1]])
    me.write("mud.toml", created + TABLES.replace(
        {"windows": '"ws2_32"', "macos": '"-framework Foundation"', "linux": 'sources = ["src/*_linux.cpp"]'}[SYSTEM],
        {"windows": '"ws2_23"', "macos": '"-framework Fundation"',
         "linux": 'sources = ["src/*_linux.cpp"]\nlinks = ["nolib"]'}[SYSTEM]))
    me.run("mud build", code=1, has=[{"windows": "ws2_23", "macos": "Fundation", "linux": "nolib"}[SYSTEM]])
    if SYSTEM != "linux":  # what the linker says without the library, and what is said of it
        me.write("mud.toml", created + TABLES.replace('links = ["ws2_32", "version"]\n', "").replace(
            'links = ["-framework Foundation"]\n', ""))
        me.run("mud build", code=range(0, 2))
    me.write("mud.toml", created + TABLES.replace("*_posix.cpp", "*_posixx.cpp"))
    me.run("mud build", code={0, 2} if WINDOWS else 2, has=[] if WINDOWS else ["_posixx.cpp"])
    me.write("mud.toml", created + TABLES)
    me.run("mud run", has=[SAYS])

    # A flag, which each compiler spells in its own way.
    flags = created + TABLES.replace("[build.windows]\n", '[build.windows]\nflags = ["/GR-"]\n') \
        + '\n[build.unix]\nflags = ["-fno-rtti"]\n'
    me.write("mud.toml", flags)
    me.run("mud run", has=[SAYS], lacks=["with type information"])
    me.write("mud.toml", flags.replace("[build.macos]\n", '[build.macos]\nflags = "-fno-rtti"\n'))
    me.run("mud build", code=2, has=["flags", "array"])
    me.write("mud.toml", created + TABLES)

    # A library on one system, on another one, and on two.
    me.run(f"mud add fmt --system {SYSTEM}", has=["Adding fmt", f"on {SYSTEM} only"])
    me.run("mud run", has=["with fmt"], lacks=["Skipping"])
    me.run("mud status", has=["fmt", "mud store"])
    me.run("mud tree", has=["fmt"])
    me.edit("mud.toml", f'systems = ["{SYSTEM}"]', f'systems = ["{OTHER}"]')
    me.run("mud run", has=["without fmt", "Skipping `fmt`", f"on {OTHER} only"])
    me.run("mud status", has=["fmt"])
    me.run("mud tree", has=["fmt"])
    me.run("mud update", has=["up to date"])
    me.edit("mud.toml", f'systems = ["{OTHER}"]', 'systems = ["unix"]')
    me.run("mud run", has=["without fmt" if WINDOWS else "with fmt"])
    me.edit("mud.toml", 'systems = ["unix"]', f'systems = ["{SYSTEM}"], profiles = ["dev"]')
    me.run("mud run", has=["with fmt"])
    me.run("mud run --release", has=["without fmt", "Skipping `fmt`"])
    me.edit("mud.toml", f'systems = ["{SYSTEM}"], profiles', 'systems = ["beos"], profiles')
    me.run("mud build", code=2, has=["beos", "linux"])
    me.edit("mud.toml", 'systems = ["beos"], profiles', f'systems = ["{OTHER}"], profiles')
    me.write("src/main.cpp", (me.files / "src/main.cpp").read_text(encoding="utf-8").replace(
        "#if __has_include(<fmt/core.h>)\n#include", "#if 1\n#include"))
    me.run("mud build", code=1, has=["fmt/core.h", "belongs to `fmt`", f"{OTHER}"])
    me.take("src/main.cpp")
    me.run("mud remove fmt", has=["Removing fmt"])
    me.run("mud add fmt --system mars", code=2, has=["mars", "linux"])

    # What has another name on each system.
    me.write("mud.toml", manifest(me) + '\n[build]\nlinks = ["Threads"]\n')
    me.run("mud run", has=[SAYS, "isolated"])
    me.edit("mud.toml", '"Threads"', '"Threads", "OpenGL"')
    if SYSTEM == "linux":
        me.run("mud build", code=range(0, 2))
        me.run("sudo apt-get update -qq && sudo apt-get install -y -qq libgl-dev")
    me.run("mud run", has=[SAYS, "isolated"])
    me.edit("mud.toml", '"Threads", "OpenGL"', '"Threads"')

    # The lines of an older project, which has to add such files itself.
    me.write("build.cmake", 'if(APPLE)\n  enable_language(OBJCXX)\n'
             '  target_sources(signpost PRIVATE "${MUD_PROJECT_DIR}/src/system_mac.mm")\nendif()\n')
    me.run("mud run", has=[SAYS, *(["build.cmake adds `src/system_mac.mm`"] if SYSTEM == "macos" else [])])
    me.delete("build.cmake")
    me.run("mud run", has=[SAYS])

    # It is given to people who do not use mud, and who need what it links as well.
    me.run("mud install --prefix dist", has=["Installing bin/signpost", "Installing lib/"])
    me.run(me.typed("dist/bin/signpost"), has=[SAYS])
    me.write("../visitor/CMakeLists.txt", CONSUMER)
    me.write("../visitor/main.cpp", (me.files / "relay/main.cpp").read_text(encoding="utf-8"))
    dist, path = (me.cwd / "dist").as_posix(), me.env["PATH"]
    me.cd("../visitor")
    me.env["PATH"] = f"{os.path.dirname(shutil.which('cmake'))}{os.pathsep}{path}"
    me.run(f'cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH={dist}"')
    me.run("cmake --build build --config Release")
    me.env["PATH"] = path
    me.run(me.typed("build/Release/visitor" if WINDOWS else "build/visitor"), has=["relayed: on " + SYSTEM])
    me.cd("../signpost")

    # A program in two forms, each with a file of its own for this system.
    me.write("mud.toml", manifest(me) + '\n[[bin]]\nname = "signpost"\nmain = "src/main.cpp"\n\n'
             '[[bin]]\nname = "sign"\nmain = "tools/sign.cpp"\n\n'
             f'[bin.{SYSTEM}]\nsources = ["tools/here.cpp"]\ndefines = ["SIGN_HERE"]\n\n'
             f'[bin.{OTHER}]\nsources = ["tools/there.cpp"]\n')
    me.write("tools/sign.cpp", "#include <cstdio>\nvoid here();\nint main() {\n#ifdef SIGN_HERE\n  here();\n#endif\n}\n")
    me.write("tools/here.cpp", '#include <cstdio>\nvoid here() { std::puts("here"); }\n')
    me.write("tools/there.cpp", "#error not for this system\n")
    me.run("mud run --bin sign", has=["here"])
    me.run("mud run --bin signpost", has=[SAYS])
    me.ends_the_day([])

    # Another project uses the library, which brings what it links.
    me.cd("..")
    me.run("mud new relay")
    me.cd("relay")
    me.write("src/main.cpp", (me.files / "relay/main.cpp").read_text(encoding="utf-8"))
    me.run("mud add signpost --path ../signpost", has=["Adding signpost"])
    me.run("mud run", has=["relayed: on " + SYSTEM, "isolated"])
    me.run("mud run --release", has=["relayed: on " + SYSTEM])
    me.cd("..")
    (me.cwd / "both").mkdir()
    me.cd("both")
    me.write("mud.toml", '[workspace]\nmembers = ["signpost", "relay"]\n')
    me.say("\n(copies signpost and relay into both)")
    for name in ("signpost", "relay"):
        shutil.copytree(me.cwd.parent / name, me.cwd / name, ignore=shutil.ignore_patterns(".mud", "mud.lock", "dist"))
    me.run("mud run -p relay", has=["relayed: on " + SYSTEM])
    me.run("mud test", has=["100% tests passed"])
