"""What each page takes as given, and what to do with the blocks that do not say it themselves.

A page is a function that goes through the page's blocks in order. A transcript is played as it is
(`play`), a file the page names is written (`write`), one that mud wrote is compared (`wrote`), and
a message is compared with what mud says in the situation (`shows`). Whatever is made here and is
not on the page is what the page tells its reader to have: a project, a library of their own."""

import hashlib
import os
import re
import shutil
import sys
import tarfile
import traceback
import zipfile
from pathlib import Path

import libs
from guide import LINUX, MACOS, REPO, WINDOWS, Problem, plain

PAGES = {}
# The pages for a machine that never ran mud. The reader of any other has built something before,
# so that CMake and Ninja are there.
FIRST = {"README.md", "docs/getting-started.md"}


def page(name, network=True):
    def register(function):
        PAGES[name] = (function, network)
        return function
    return register


def install(guide):
    """The page's install line, with the archive of this mud in place of the newest release's."""
    if WINDOWS:
        name = "mud-x86_64-pc-windows-msvc.zip"
        with zipfile.ZipFile(guide.server / name, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.write(guide.mud, "mud.exe")
    else:
        arch = "universal-apple-darwin" if MACOS else f"{os.uname().machine}-unknown-linux-musl"
        name = f"mud-{arch}.tar.gz"
        with tarfile.open(guide.server / name, "w:gz") as archive:
            archive.add(guide.mud, "mud")
    content = (guide.server / name).read_bytes()
    (guide.server / f"{name}.sha256").write_text(f"{hashlib.sha256(content).hexdigest()}  {name}\n")
    guide.env["MUD_DOWNLOAD_URL"] = guide.url
    said = guide.sh()
    if said:
        for part in ("installed mud", "is not on your PATH", "to uninstall mud"):
            if part not in said:
                guide.problem("the script prints the line for PATH and the one that uninstalls", said)
        # The new terminal that the page asks for.
        guide.env["PATH"] = str(guide.home / ".local" / "bin") + os.pathsep + guide.env["PATH"]
        guide.expect("mud --version", has="mud ")


def machine_zlib(guide):
    """The zlib that a page finds on the machine: a Mac has one, on Linux it is a package, and on
    Windows this is the one of vcpkg, where there is one."""
    vcpkg = os.environ.get("VCPKG_INSTALLATION_ROOT")
    if WINDOWS and vcpkg:
        out, code = guide.run(f"& '{vcpkg}\\vcpkg.exe' install zlib:x64-windows")
        if code:
            raise Problem(f"vcpkg does not install zlib:\n{out}")
        # Away from vcpkg, which mud knows by its folder: as somebody installed it.
        prefix = str(guide.root / "installed")
        shutil.copytree(f"{vcpkg}\\installed\\x64-windows", prefix, dirs_exist_ok=True)
        guide.env["CMAKE_PREFIX_PATH"] = prefix
        guide.env["PATH"] = f"{prefix}\\bin;" + guide.env["PATH"]


def documented_packages(guide, line):
    """An install line in the text of a page, where packages may be installed: a machine of the CI,
    whose apt asks nothing (guides.yml)."""
    if LINUX and os.environ.get("GITHUB_ACTIONS"):
        guide.told(line)


def packaged(guide):
    guide.leave("a package manager, which has the released mud")


@page("README.md")
def readme(guide):
    for block in guide:
        if block.heading == "Install":
            install(guide)
        elif block.lang == "mud":
            guide.play()
        elif guide.named() or "`src/main.cpp`" in block.before:
            guide.write("src/main.cpp")
    machine_zlib(guide)
    guide.new("mud new viewer")  # what the page says of an existing project, in short
    libs.viewer(guide)
    guide.told("mud build")
    guide.told("mud add zlib")
    guide.expect("mud build")
    guide.told("mud remove zlib")
    guide.expect("mud build")
    guide.told("mud help")


@page("docs/getting-started.md")
def getting_started(guide):
    for block in guide:
        if block.heading == "Install":
            install(guide)
        elif block.heading == "Check the installation":
            # The compiler, Apple's git and what else belongs to a Mac are another machine's elsewhere.
            guide.play(only=lambda line: MACOS or not re.match(r"ok +(compiler|xcode|git) ", line))
        elif block.lang == "mud":
            guide.play()
        elif block.lang == "toml":
            guide.wrote()
            if "[dependencies]" in block.text:
                guide.told("mud search json")
        elif guide.named():
            guide.write(guide.named())
        elif block.lang == "cpp":
            guide.write("src/main.cpp")


@page("docs/install.md")
def installing(guide):
    for block in guide:
        if block.heading == "Uninstall":
            guide.leave("tests/first_hour/week.py uninstalls it")
        elif block.heading == "Build `mud` from source":
            guide.leave("what every run of the CI does")
        else:
            packaged(guide)


CALC = {"src/bin/one.cpp": "int main() {}\n", "src/bin/two.cpp": "int main() {}\n"}


@page("docs/new-project.md")
def new_project(guide):
    for block in guide:
        if block.heading == "Several programs":
            guide.told("mud new hello")
            guide.told("mud new calc --lib")
            guide.run("cd calc")
            for name, text in CALC.items():
                guide.write(name, text)
            guide.play()
            guide.told("mud build")
            guide.told("mud test")
            calc = guide.cwd
        elif block.heading == "Files your program opens" and block.lang == "toml":
            guide.new("mud new game", "opens-files")
            guide.append("mud.toml")
            guide.write("assets/level1.txt", "a level\n")
        elif block.heading == "Files your program opens":
            guide.write("src/main.cpp", block.text.replace('"level1.txt");\n', '"level1.txt");\n  return level ? 0 : 1;\n'))
            guide.played()
            guide.expect("mud run")
            guide.cwd = calc
        elif block.heading == "A program with windows":
            guide.new("mud new game", "windows")
            guide.append("mud.toml")
            guide.expect("mud run", has="Game.app/Contents/MacOS/Game" if MACOS else "bin/Game")
            guide.cwd = calc
        elif block.heading == "Tests" and "args" in block.text:
            guide.write("tests/parse.cpp", '#include <cstdio>\nint main(int count, char** words) { return count != 2 || !std::fopen(words[1], "r"); }\n')
            guide.write("tests/data/small.txt", "x\n")
            guide.append("mud.toml", "\n" + block.text)
            guide.played()
            guide.expect("mud test", has="100% tests passed out of 1")
        elif block.heading == "Tests" and "script" in block.text:
            # Its `python3` is the one that plays this page.
            guide.write("src/bin/calc.cpp", "int main() {}\n")
            guide.write("tests/spec.py", "import subprocess, sys\nsys.exit(subprocess.run([sys.argv[1]]).returncode)\n")
            guide.append("mud.toml", "\n" + block.text.replace("python3", Path(sys.executable).name))
            guide.played()
            guide.env["PATH"] += os.pathsep + str(Path(sys.executable).parent)
            guide.expect("mud test", has="100% tests passed out of 2")
            guide.append("mud.toml", '\n[[test]]\nmain = "tests/*.cpp"\n')  # as the text after it says
            guide.write("tests/fails.cpp", "int main() {}\n")
            guide.expect("mud test", has="100% tests passed out of 4")
        elif block.heading == "Tests":
            guide.write("tests/add.cpp", "int main() {}\n")
            guide.write("tests/parse.cpp", "int main() {}\n")
            guide.told("mud test add parse", has="100% tests passed out of 2")
            guide.play()
            guide.write("tests/fails.cpp", '#include <cassert>\n#include <cstdio>\nint main() { std::puts("said so"); std::fflush(stdout); assert(1 == 2); }\n')
            guide.expect("mud test fails", code=1, has=["said so", "1 == 2"])
        elif block.heading == "The version in your code" and block.lang == "c":
            guide.new("mud new calc", "calc-version")
            guide.write("src/version.h.in")
        elif block.heading == "The version in your code":
            guide.write("src/main.cpp")
            guide.expect("mud run", has="calc 0.1.0 (")
        elif block.heading == "C++ version and warnings" and "flags" in block.text:
            guide.append("mud.toml", "\n" + block.text)
            guide.played()
            guide.write("src/main.cpp", "#if defined(__GXX_RTTI) || defined(_CPPRTTI)\n#error rtti\n#endif\nint main() { return GAME_TRACE - 1; }\n")
            guide.expect("mud run")
        elif block.heading == "C++ version and warnings":
            guide.new("mud new game")
            guide.write("mud.toml")
            guide.write("src/main.cpp", "static_assert(__cplusplus > 202002L || _MSVC_LANG > 202002L);\nint main() { return GAME_TRACE - 1; }\n".replace("_MSVC_LANG", "_MSVC_LANG" if WINDOWS else "0"))
            guide.expect("mud run")
        elif block.heading == "Your own folder names" and "private-include" in block.text:
            guide.new(None, "own-patterns")
            guide.write("mud.toml", '[package]\nname = "calc"\nversion = "0.1.0"\n\n' + block.text)
            guide.write("headers/calc.hpp", "int add(int, int);\n")
            guide.write("extern/stb/zero.h", "#define ZERO 0\n")
            guide.write("core/add.cpp", "#include <calc.hpp>\n#include <zero.h>\nint add(int a, int b) { return a + b + ZERO; }\n")
            guide.write("core/deep/add_bench.cpp", "#error a benchmark\n")
            guide.write("checks/support/check.hpp", "#define CHECK(x) return !(x)\n")
            for name in ("arith", "more"):
                guide.write(f"checks/{name}.cpp", "#include <calc.hpp>\n#include <check.hpp>\nint main() { CHECK(add(1, 2) == 3); }\n")
            guide.played()
            guide.expect("mud test", has="100% tests passed out of 2")
        elif block.heading == "Your own folder names":
            guide.new(None, "own")
            guide.write("mud.toml")
            guide.write("headers/calc.hpp", "int add(int, int);\n")
            guide.write("core/deep/add.cpp", "#include <calc.hpp>\nint add(int a, int b) { return a + b; }\n")
            guide.write("apps/cli.cpp", "#include <calc.hpp>\nint main() { return add(1, -1); }\n")
            guide.write("checks/arith.cpp", "#include <calc.hpp>\nint main() { return add(1, -1); }\n")
            guide.expect("mud run")
            guide.expect("mud test", has="100% tests passed out of 1")
        elif block.heading == "Custom CMake: `build.cmake`":
            guide.new()
            guide.write("build.cmake")
            guide.expect("mud run", has="Hello from hello!")
            guide.told("mud build --release")
    guide.told("mud clean")
    guide.new(None, "initialised")
    guide.told("mud init")
    guide.new(None, "initialised-library")
    guide.told("mud init --lib")
    guide.new(None, "My App")
    guide.told("mud init --name my-app")


@page("docs/build-cmake.md", network=False)
def build_cmake(guide):
    main = "int main() {}\n"
    for block in guide:
        heading = block.heading
        if heading == "Set a flag" and "SYSTEM_PROCESSOR" in block.text:
            guide.new("mud new packer")
            guide.write("src/crc_sse42.cpp", "#ifdef __SSE4_2__\nint crc() { return 0; }\n#elif defined(__x86_64__)\n#error no SSE 4.2\n#else\nint crc() { return 0; }\n#endif\n")
            guide.write("src/main.cpp", "int crc();\nint main() { return crc(); }\n")
            guide.write("build.cmake")
            guide.expect("mud run")
        elif heading == "Set a flag":
            guide.new()
            guide.write("build.cmake")
            guide.expect("mud run", has="Hello from hello!")
        elif heading == "Generate a source file":
            guide.new("mud new tool")
            guide.write("src/config.h.in", "#cmakedefine HAVE_POLL\n")
            guide.write("src/main.cpp", '#include <config.h>\n#if defined(HAVE_POLL) == defined(_WIN32)\n#error not checked\n#endif\nint main() {}\n')
            guide.write("build.cmake")
            guide.expect("mud run")
        elif heading == "Precompile headers":
            guide.new("mud new render --lib")
            guide.write("build.cmake")
            guide.expect("mud build")
        elif heading == "Use a C++20 module":
            if not WINDOWS:
                guide.leave("needs Visual C++ or GCC 14: tests/e2e/test_systems.py builds it on Windows")
                continue
            guide.new("mud new tool")
            guide.write("src/shapes.cppm", "export module shapes;\nexport int sides() { return 3; }\n")
            guide.write("src/main.cpp", "import shapes;\nint main() { return sides() - 3; }\n")
            guide.write("build.cmake")
            guide.expect("mud run")
        elif heading == "Change the Mac application":
            if "Info.plist" not in block.text:
                guide.new("mud new game")
                guide.append("mud.toml", '[[bin]]\nname = "Game"\nmain = "src/main.cpp"\ngui = true\n')
            guide.write("build.cmake")
            guide.write("art/Info.plist", "<plist><!-- mine --></plist>\n")
            guide.expect("mud run")
            if MACOS:
                made = guide.cwd / ".mud/build/dev/bin/Game.app/Contents/Info.plist"
                wanted = "mine" if "Info.plist" in block.text else "My Great Game"
                if wanted not in made.read_text(encoding="utf-8"):
                    guide.problem(wanted, made.read_text(encoding="utf-8"))
        elif heading == "Files that `mud` compiles already":
            if not MACOS:
                guide.leave("for macOS: tests/e2e/test_systems.py has a file of each system")
                continue
            guide.new("mud new viewer")
            guide.write("src/window.mm", "#import <Cocoa/Cocoa.h>\nint window() { return NSApp == nil ? 0 : 1; }\n")
            guide.write("src/main.cpp", "int window();\nint main() { return window(); }\n")
            guide.append("mud.toml", '[build.macos]\nlinks = ["-framework Cocoa"]\n')
            guide.write("build.cmake", 'enable_language(OBJCXX)\ntarget_sources(bin_viewer PRIVATE "${MUD_PROJECT_DIR}/src/window.mm")\n')
            guide.shows(guide.expect("mud run", has=", isolated"))
        elif heading == "Look something up on your machine":
            guide.new()
            guide.append("mud.toml")
            if '"*"' in block.text:
                guide.write("build.cmake", 'if(NOT "$ENV{ANYTHING}" STREQUAL "seen")\n  message(FATAL_ERROR "not open")\nendif()\n')
                guide.env["ANYTHING"] = "seen"
                guide.expect("mud build", has="no library from this machine")
            else:
                guide.write("build.cmake", 'if(NOT "$ENV{BUILD_NUMBER}" STREQUAL "68")\n  message(FATAL_ERROR "not let through")\nendif()\n')
                guide.env["BUILD_NUMBER"] = "68"
                guide.expect("mud build")
        elif heading == "Install more files":
            guide.leave("a library that users of another link: tests/e2e/test_install.py installs one")
        elif heading == "Pass a setting from `mud.toml`":
            guide.new("mud new planets")
            guide.append("mud.toml")
            guide.write("build.cmake", 'if(NOT "${LARGE_PLANET_KM}" EQUAL 25000)\n  message(FATAL_ERROR "not set")\nendif()\n')
            guide.expect("mud build")
        elif heading == "Names you can use":
            guide.new()
            guide.write("build.cmake")
            guide.write("src/main.cpp", 'static_assert(sizeof(GAME_NAME) == 5);\n' + main)
            guide.write("tests/one.cpp", 'static_assert(sizeof(GAME_NAME) == 5);\n' + main)
            guide.expect("mud test", has="100% tests passed out of 1")


@page("docs/ship.md", network=False)
def ship(guide):
    elsewhere = "a project that mud does not build: tests/e2e/test_install.py builds it"
    for block in guide:
        if block.heading == "A program with windows":
            if not MACOS:
                guide.leave("for macOS: tests/e2e/test_files_and_gui.py installs one on each system")
                continue
            guide.new("mud new game")
            guide.append("mud.toml", '[[bin]]\nname = "Game"\nmain = "src/main.cpp"\ngui = true\n')
            guide.play()
        elif block.lang == "mud":
            guide.new("mud new calc --lib" if block.heading == "A library" else "mud new hello")
            guide.play()
        elif "find_package" in block.text:
            guide.leave(elsewhere)
        elif "links" in block.text:
            guide.leave("needs a library: tests/e2e/test_install.py takes one off the list")
        else:
            guide.sh()
            if not WINDOWS and not (guide.cwd / "stage/usr/local/lib/libcalc.a").is_file():
                guide.problem("the files are in stage/usr/local", "they are not")


@page("docs/editors.md")
def editors(guide):
    for _ in guide:
        guide.leave("a setting of VS Code: tests/first_hour/week.py asks clangd")


@page("docs/dependencies.md")
def dependencies(guide):
    for block in guide:
        heading = block.heading
        if heading == "Find a library":
            guide.new()
            guide.play()
        elif heading == "Add it":
            if block.lang == "mud":
                guide.play()
                guide.told("mud info fmt", has="11.2.0")
            else:
                guide.new(where="written")
                guide.write("mud.toml", plain_manifest(guide, block.text))
                guide.played()
                guide.expect("mud build")
                guide.new(where="several")
                guide.told("mud add fmt nlohmann-json")
        elif heading == "For tests only":
            guide.new()
            guide.play()
        elif heading == "Choose a version":
            choose_version(guide, block)
        elif heading == "Update":
            libs.tinymath(guide)
            guide.new()
            guide.expect("mud add tinymath --git https://example.com/tinymath.git --branch main")
            guide.expect("mud build")
            libs.tinymath(guide, "// changed\n")
            guide.play()
        elif heading == "Breaking releases":
            guide.new()
            guide.told("mud add fmt@11.2.0")
            guide.shows(guide.expect("mud update"))
            guide.told("mud update fmt@12.2.1")
        elif heading == "Withdrawn versions":
            guide.leave("a version that is withdrawn from the index: tests/e2e/test_index_versions.py makes one")
        elif heading == "Remove":
            guide.new()
            guide.expect("mud add fmt")
            guide.play()
        elif heading == "See what you use":
            guide.new()
            guide.expect("mud add fmt")
            guide.expect("mud build")
            guide.play()
        elif heading == "Use a shared library":
            guide.new()
            guide.append("mud.toml")
            guide.write("src/main.cpp", libs.FMT_MAIN)
            guide.expect("mud run", has="hello from fmt")
        elif heading == "Private repositories":
            guide.leave("needs somebody's token")


@page("docs/from-machine.md", network=False)
def from_machine(guide):
    for block in guide:
        guide.leave("what a machine has installed: tests/e2e/test_from_machine.py makes one of each")


@page("docs/library-settings.md")
def library_settings(guide):
    for block in guide:
        heading = block.heading
        if heading == "Turn a feature on or off":
            using(guide, "spdlog", block.text, '#include <spdlog/spdlog.h>\nint main() { spdlog::info("logged"); }\n')
            guide.played()
            guide.expect("mud run", has="logged")
        elif heading == "Use your own copy":
            guide.leave("a fork that is somebody's own")
        elif heading == "Change a library that another one brings":
            a_library_that_asks(guide)
            guide.new()
            guide.write("mud.toml", plain_manifest(guide, '[dependencies]\nmylib = { git = "https://example.com/mylib.git" }\n\n' + block.text))
            guide.played()
            guide.expect("mud build")
            guide.expect("mud tree", has="fmt 11.2.0")
        elif heading == "Only in dev builds":
            one_profile(guide, block)
        elif heading == "Debug a library":
            guide.new("mud new stepped")
            guide.expect("mud add fmt")
            guide.append("mud.toml")
            guide.expect("mud build")


def plain_manifest(guide, dependencies):
    """The project's mud.toml with the page's tables in place of its [dependencies]."""
    text = (guide.cwd / "mud.toml").read_text(encoding="utf-8")
    return text.split("[dependencies]")[0].rstrip() + "\n\n" + dependencies


def one_profile(guide, block):
    if block.lang == "mud":
        guide.new("mud new game")
        guide.play()
    elif block.lang == "toml":
        guide.wrote()
    elif block.lang == "cpp":
        guide.write("src/main.cpp")
        guide.expect("mud run --release", has="a frame")
        guide.expect("mud run", has="a frame")
        guide.expect("mud tree", has="tracy 0.15.1 (dev only)")
    elif block.lang == "cmake":
        guide.write("src/main.cpp", "#ifdef GAME_PROFILER\n#include <tracy/Tracy.hpp>\n#endif\nint main() {}\n")
        guide.write("build.cmake")
        guide.expect("mud build --release")
        guide.expect("mud build")
    elif "error:" in block.text:
        guide.write("src/main.cpp", "\n#include <tracy/Tracy.hpp>\nint main() { ZoneScoped; }\n")
        # The line of the compiler is its own on each system.
        guide.shows(guide.expect("mud build --release", code=1), only=lambda line: "fatal error" not in line)
    else:
        guide.shows(guide.expect("mud build --release"))


def a_library_that_asks(guide):
    guide.library("mylib", {
        "mud.toml": '[package]\nname = "mylib"\nversion = "0.1.0"\n\n[dependencies]\nfmt = "12.2.1"\nzlib = "1.4"\n',
        "include/mylib.hpp": "int mylib();\n", "src/mylib.cpp": "int mylib() { return 1; }\n"})


def choose_version(guide, block):
    if "Raising" in block.text:
        a_library_that_asks(guide)
        guide.new()
        guide.write("mud.toml", plain_manifest(guide, '[dependencies]\nzlib = "1.3.1"\nmylib = { git = "https://example.com/mylib.git" }\n'))
        guide.shows(guide.expect("mud build"))
    else:
        guide.new()
        guide.write("mud.toml", plain_manifest(guide, '[dependencies]\nfmt = "11.2.0"\nmylib = { git = "https://example.com/mylib.git" }\n'))
        guide.shows(guide.expect("mud build", code=True))
        guide.told("mud update fmt@12.2.1")
        guide.expect("mud build")


# A project that uses a library of the page: its name in mud.toml says which.
def using(guide, name, entry, main="int main() {}\n"):
    guide.new(f"mud new app-{name}")
    guide.write("mud.toml", plain_manifest(guide, entry if entry.startswith("[") else f"[dependencies]\n{name} = {entry}\n"))
    guide.write("src/main.cpp", main)


FAILS = {  # the libraries of "When the build fails", by the start of what mud says
    "error: `shlib`": "shlib", "error: `multi`": "multi", "error: `noinst`": "noinst", "error: `cdict`": "cdict",
}


def failing_library(guide, block):
    """One of FAILS, added as the page adds a library, and built."""
    name = next(name for start, name in FAILS.items() if block.text.startswith(start))
    getattr(libs, name)(guide)
    guide.new("mud new hello")
    guide.expect(f"mud add {name} --git https://example.com/{name}.git")
    guide.shows(guide.expect("mud build", code=True))
    return name


@page("docs/adding-libraries.md", network=False)
def adding_libraries(guide):
    libs.tinymath(guide)
    guide.archive("tinyjson-1.0.0", libs.cmake_library("tinyjson"))
    for block in guide:
        heading = block.heading
        if heading == "From a git repository":
            if block.lang == "mud":
                guide.new()
                guide.write("src/main.cpp", libs.TINYMATH_MAIN)
                guide.play()
            else:
                guide.wrote()
                guide.told("mud update")
        elif heading == "From an archive":
            guide.play()
            guide.write("src/main.cpp", libs.TINYMATH_MAIN.replace("tinymath", "tinyjson"))
            guide.expect("mud run", has="42")
        elif heading == "From a folder":
            if block.lang == "mud":
                for path, text in libs.cmake_library("shapes").items():
                    guide.write(f"../shapes/{path}", text)
                guide.play()
            else:
                guide.wrote()
                guide.expect("mud build")
                guide.write("../shapes/shapes.cpp", "int shapes() { return 1; }\n")
                guide.expect("mud build", has="Building shapes")
        elif heading == "When the build fails" and block.lang == "toml":
            libs.greeter(guide)
            using(guide, "greeter", block.text, "#include <greeter/core.hpp>\nint main() { return core() - 42; }\n")
            guide.played()
            guide.expect("mud run")
        elif heading == "When the build fails":
            name = failing_library(guide, block)
            fix = {"shlib": "options = { SHLIB_DYNAMIC = false }", "multi": 'targets = ["multi::alpha"]',
                   "noinst": 'build = "sources"\nsources = { files = ["noinst.cpp"] }'}[name]
            guide.write("mud.toml", plain_manifest(guide, f'[dependencies.{name}]\ngit = "https://example.com/{name}.git"\n{fix}\n'))
            guide.expect("mud build")
        elif heading == "A library without CMake":
            recipe(guide, block)


def recipe(guide, block):
    """A library with a build of its own, as the page writes its entry."""
    name = re.search(r"dependencies\.(\w+)", block.text)[1]
    mains = {name: f'extern "C" {{\n#include <{name}.h>\n}}\nint main() {{ return {name}() - 7; }}\n' for name in ("cdict", "oldlib", "mk")}
    text = block.text
    if name == "cdict":
        libs.cdict(guide, "v1.0.0")
    elif name == "netlib":
        guide.library("netlib", {"src/net.c": "int net(void) { return 7; }\n", "include/net.h": "int net(void);\n"})
        mains[name] = 'extern "C" {\n#include <net.h>\n}\nint main() { return net() - 7; }\n'
        text = '[dependencies.netlib]\ngit = "https://example.com/netlib.git"\nbuild = "sources"\n\n' + text
    elif name == "inih":
        if guide.offline:
            return guide.leave("inih is fetched")
        mains[name] = "#include <INIReader.h>\nint main() { return INIReader(\"none.ini\").ParseError() == 0; }\n"
    elif WINDOWS:
        return guide.leave("no configure script and no make on Windows, as the page says")
    elif name == "oldlib":
        libs.oldlib(guide)
        sha = hashlib.sha256((guide.server / "oldlib-1.0.tar.gz").read_bytes()).hexdigest()
        text = text.replace("<64 hexadecimal characters>", sha).replace("https://example.com", guide.url)
        if guide.offline:
            text = text.replace('deps = ["zlib"]\n', "")
    else:
        libs.mk(guide)
    using(guide, name, text, mains[name])
    guide.played()
    guide.expect("mud run")


@page("docs/recipes.md", network=False)
def recipes(guide):
    for block in guide:
        recipe(guide, block)


@page("docs/library-authors.md", network=False)
def library_authors(guide):
    for block in guide:
        if block.lang == "sh":
            guide.leave("the address of somebody's own library")
            continue
        files = libs.greeter_files("yourlib") if "YOURLIB" in block.text else libs.CDICT
        guide.new(None, f"author-{block.line}")
        for path, text in files.items():
            guide.write(f"yourlib/{path}", text)
        guide.write("yourlib/mud-package.toml")
        guide.expect("mud new scratch")
        guide.run("cd scratch")
        guide.told("mud add yourlib --path ../yourlib")
        guide.expect("mud build")


@page("docs/adopting.md")
def adopting(guide):
    machine_zlib(guide)
    for block in guide:
        heading = block.heading
        if block.lang == "cmake":
            guide.new(None, "viewer")
            guide.write("CMakeLists.txt")
            guide.write("main.cpp", libs.VIEWER_MAIN)
        elif heading == "When every library has moved":
            guide.expect("mud add zlib")
            guide.expect("mud build", has="delete `from-machine")
            text = (guide.cwd / "mud.toml").read_text(encoding="utf-8")
            guide.write("mud.toml", text.replace('from-machine = ["*"]\n', ""))
            guide.play()
        elif block.lang == "mud":
            guide.play()
        elif block.lang == "sh":
            guide.played()
            guide.expect("mud init --pure", has="Creating mud.pure.toml: 1 program")
            guide.expect("mud compare", has="No difference")
        else:
            guide.wrote()


@page("docs/drop-cmake.md")
def drop_cmake(guide):
    machine_zlib(guide)
    for block in guide:
        heading = block.heading
        if block.lang == "cmake":
            guide.new(None, "viewer")
            guide.write("CMakeLists.txt")
            guide.write("version.h.in", '#define VIEWER_VERSION "@PROJECT_VERSION@"\n')
            guide.write("include/image.h", "int width();\n")
            guide.write("src/image.cpp", '#include "image.h"\nint width() { return 64; }\n')
            guide.write("src/scale.cpp", "int scale() { return 2; }\n")
            guide.write("main.cpp", '#include <zlib.h>\n#include "image.h"\n#include "version.h"\n'
                                    "int main() { return width() == 64 && zlibVersion() ? 0 : 1; }\n")
            guide.expect("mud add zlib")
            guide.expect("mud build")
        elif block.lang == "mud" and "1 difference" in block.text:
            written = (guide.cwd / "mud.pure.toml").read_text(encoding="utf-8")
            guide.write("mud.pure.toml", written.replace('defines = ["USE_SSL"]\n', ""))
            guide.play()
            guide.write("mud.pure.toml", written)
        elif block.lang == "mud":
            guide.play()
        elif block.lang == "toml":
            guide.wrote("mud.pure.toml")
        elif block.lang == "sh":
            guide.played()
            guide.expect("mud test --pure")


@page("docs/cmake-projects.md")
def cmake_projects(guide):
    for block in guide:
        heading = block.heading
        if heading == "Isolate the project from the start":
            guide.env.pop("VCPKG_ROOT", None)
            guide.new(None, "isolated/viewer")
            machine_zlib(guide)  # in this folder: vcpkg installs none beside a vcpkg.json
            guide.write("CMakeLists.txt", libs.VIEWER)
            guide.write("main.cpp", libs.VIEWER_MAIN)
            guide.play()
        elif heading == "FetchContent and CPM":
            libs.tinymath(guide)
            guide.new(None, "fc")
            guide.write("CMakeLists.txt", libs.FC)
            guide.write("main.cpp", libs.TINYMATH_MAIN)
            guide.told("mud init --isolated")
            guide.play()
        elif heading == "vcpkg and Conan":
            vcpkg = os.environ.get("VCPKG_INSTALLATION_ROOT")
            if not vcpkg:
                guide.leave("needs vcpkg")
                continue
            guide.env.pop("CMAKE_PREFIX_PATH", None)
            guide.env["VCPKG_ROOT"] = vcpkg
            guide.new(None, "ported")
            guide.write("vcpkg.json", '{ "name": "ported", "version": "1.0", "dependencies": ["fmt", "nlohmann-json"] }\n')
            guide.write("CMakeLists.txt", libs.PORTED)
            guide.write("main.cpp", libs.PORTED_MAIN)
            guide.told("mud init")
            guide.wrote()
            guide.expect("mud run", has="hello from fmt")
            guide.told("mud add fmt")
            guide.expect("mud run", has="hello from fmt")
        elif heading == "Homebrew":
            brew = shutil.which("brew")
            prefix = Path(brew).parents[1] if brew else Path("/nowhere")
            if not all((prefix / "opt" / name).exists() for name in ("libpng", "zstd", "pkgconf")):
                guide.leave("needs Homebrew with libpng, zstd and pkgconf")
                continue
            guide.new(None, "brewed")
            guide.write("CMakeLists.txt", libs.BREWED)
            guide.write("main.c", libs.BREWED_MAIN)
            guide.expect("mud build")
            guide.play()
        elif heading == "Options and other settings":
            guide.leave("one of each key: tests/e2e/test_wrapped_manifest.py")


@page("docs/workspaces.md", network=False)
def workspaces(guide):
    for block in guide:
        heading = block.heading
        if heading == "Set one up" and block.lang == "mud":
            manifest = next(block.text for block in guide.blocks if block.lang == "toml")
            tree = next(block.text for block in guide.blocks if block.lang == "text")
            guide.play()
            guide.write("mud.toml", manifest)
            # The page's tree, by the last part of each line.
            for name in re.findall(r"^ *(?:[\w-]+/)*([\w.-]+)", tree, re.M):
                if name != "repo" and not [path for path in guide.cwd.rglob(name)]:
                    guide.problem(name, "`mud new` does not make this")
        elif heading == "Set one up":
            guide.played()  # written and compared at the transcript below them
        elif heading == "Use one member in another":
            if block.lang == "cpp":
                guide.write("src/main.cpp")
            else:
                guide.play() if block.lang == "mud" else guide.wrote()
        elif heading == "Build, run and test":
            guide.play()
            guide.told("mud test", has="100% tests passed out of 1")
            guide.expect("mud test -p greet")
        elif heading == "Libraries that members share":
            for member, options in (("greet", "{ version = \"1.4\", options = { ZLIB_BUILD_TESTING = false } }"), ("apps/app", '"1.4"')):
                text = (guide.cwd / member / "mud.toml").read_text(encoding="utf-8")
                if "[dependencies]" not in text:
                    text += "\n[dependencies]\n"
                guide.write(f"{member}/mud.toml", text.replace("[dependencies]\n", f"[dependencies]\nzlib = {options}\n"))
            guide.shows(guide.expect("mud build", code=True))
        elif heading == "Run one member's program while you build another":
            guide.new(line=None, where="levels")
            guide.write("mud.toml", '[workspace]\nmembers = ["packer", "game"]\n')
            guide.write("packer/mud.toml", '[package]\nname = "packer"\nversion = "0.1.0"\n')
            guide.write("packer/src/main.cpp", "#include <fstream>\nint main(int, char** a) { std::ofstream(a[2]) << "
                         "\"extern const int level; const int level = \" << std::ifstream(a[1]).rdbuf() << ';'; }\n")
            guide.write("game/mud.toml", '[package]\nname = "game"\nversion = "0.1.0"\n')
            guide.write("game/level.txt", "7")
            guide.write("game/src/main.cpp", "#include <cstdio>\nextern const int level;\n"
                         "int main() { std::printf(\"level %d\\n\", level); }\n")
            guide.write("game/build.cmake")
            guide.expect("mud run -p game", has="level 7")
        elif heading == "A member for one system":
            guide.new("mud new only --lib")
            guide.append("mud.toml")
            guide.write("src/only.cpp", "#ifndef _WIN32\n#error for Windows\n#endif\n")
            guide.write("tests/only.cpp", "int main() {}\n")
            guide.expect("mud build")


# ---------------------------------------------------------------- troubleshooting


ENTRIES = {}


def entry(heading):
    def register(function):
        ENTRIES[heading] = function
        return function
    return register


@page("docs/troubleshooting.md", network=False)
@page("docs/troubleshooting-libraries.md", network=False)
@page("docs/troubleshooting-cmake.md", network=False)
def troubleshooting(guide):
    """Each entry: the situation, the message the page quotes, what it says to do, and the end of it.
    An entry gets its blocks one after another, or none when the page has the message in its text."""
    done = set()
    for block in guide:
        done.add(block.heading)
        play_entry(guide, block)
    for heading in re.findall(r"^### (.*)$", guide.text, re.M):
        if heading in done:
            continue
        guide.block = type(guide.blocks[0])(heading, "", "", guide.text.split(f"### {heading}")[0].count("\n") + 1, "")
        if heading in ENTRIES:
            play_entry(guide, None)
        else:
            guide.leave(BY_HAND.get(heading) or "nothing says how to play it")
            if heading not in BY_HAND:
                guide.problem(heading, "tests/guides/pages.py has no such entry")


def play_entry(guide, block):
    """An entry that cannot be played to its end leaves the others to be played."""
    environment = dict(guide.env)
    try:
        ENTRIES[guide.block.heading](guide, block)
    except Exception:
        guide.problem("(the rest of this entry)", traceback.format_exc())
    guide.env = environment


BY_HAND = {  # entries that are no message of mud's, or need a machine in a state of its own
    "macOS blocks `mud`": "a browser and a window of macOS",
    "The compiler does not know the C++ standard": "needs an old compiler: compilers.yml has them",
    "A header of the library itself is missing": "tests/e2e/test_deps_errors.py",
    "The server refuses": "needs a server that refuses: tests/unit/util/fetch_test.cpp",
    "Behind a proxy": "needs a proxy: tests/first_hour/week.py",
    "A project on a network share": "needs a share of Windows: tests/first_hour/week.py",
    "A library in the store is damaged": "tests/e2e/test_interrupted.py",
    "It fails after `mud add`": "advice, not a message",
    "`LNK2038` or `__imp_` symbols on Windows": "tests/e2e/test_msvc_runtime.py",
    "Tests that register themselves do not run": "advice, not a message",
    "The sanitizer's library is missing": "needs Fedora: tests/distributions/later.py",
}


@entry("No project found")
def no_project(guide, block):
    guide.new("mud new hello")
    guide.cwd = guide.cwd.parent
    guide.shows(guide.expect("mud build", code=2))
    guide.told("mud -C hello build", where="mud -C <folder> build")


@entry("Unknown table or key")
def unknown_table(guide, block):
    guide.new()
    guide.append("mud.toml", "[dev-dependecies]\n")
    guide.shows(guide.expect("mud build", code=2))
    guide.new()
    guide.append("mud.toml", "[profile.dev]\n")
    guide.expect("mud build", code=2, has="is not supported yet")


@entry("Cannot insert into existing inline table")
def inline_table(guide, block):
    guide.new()
    guide.write("mud.toml", plain_manifest(guide, '[dependencies]\nmk = { git = "https://example.com/mk.git", tag = "v1.0" }\n\n[dependencies.mk.windows]\nbuild = "sources"\n'))
    guide.shows(guide.expect("mud build", code=2))


@entry("A pattern that matches no file")
def no_match(guide, block):
    guide.new("mud new p1")
    guide.append("mud.toml", '[lib]\nsources = ["lib/**/*.cpp"]\n')
    guide.shows(guide.expect("mud build", code=2))


@entry("Several programs, or none")
def several(guide, block):
    guide.new("mud new calc --lib")
    guide.expect("mud run", code=True, has="has no executable to run")
    for name, text in CALC.items():
        guide.write(name, text)
    guide.shows(guide.expect("mud run", code=True))
    guide.told("mud run --bin one")


@entry("`CMakeLists.txt` beside `mud.toml`")
def beside(guide, block):
    guide.new()
    guide.write("CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(hello CXX)\nadd_executable(hello src/main.cpp)\n")
    if block.lang == "toml":
        guide.append("mud.toml")
        guide.expect("mud build")
    else:
        guide.shows(guide.expect("mud build", code=2))


@entry("Git tracks files in `.mud/`")
def tracked(guide, block):
    guide.new()
    guide.expect("mud build")
    guide.write(".gitignore", "")
    guide.git(guide.cwd, "init", "-q")
    guide.git(guide.cwd, "add", "--force", ".mud/lock")
    guide.shows(guide.expect("mud build", code=True))
    guide.told("git rm -r --cached .mud", where="git rm -r --cached .mud")
    guide.write(".gitignore", ".mud/\n")
    guide.git(guide.cwd, "add", "--all")
    guide.git(guide.cwd, "commit", "-q", "-m", "Without .mud")
    guide.expect("mud build")


@entry("A `.mud.old/` folder appears")
def old_folder(guide, block):
    first = guide.new()
    guide.expect("mud build")
    guide.write(".mud/mine.txt", "mine\n")
    shutil.copytree(first, first.parent / "copy")
    guide.run("cd ../copy")
    guide.expect("mud build")
    if not (guide.cwd / ".mud.old" / "mine.txt").exists():
        guide.problem("`mud` moved them there", f"there is no .mud.old/mine.txt: {sorted(p.name for p in guide.cwd.iterdir())}")


@entry("A merge conflict in `mud.lock`")
def conflict(guide, block):
    libs.tinymath(guide)
    libs.cdict(guide)
    guide.library("other", libs.cmake_library("other"))
    guide.new()
    guide.git(guide.cwd, "init", "-q")
    guide.git(guide.cwd, "add", "--all")
    guide.git(guide.cwd, "commit", "-q", "-m", "First")
    for branch, name in (("theirs", "other"), ("main", "tinymath")):
        if branch != "main":
            guide.git(guide.cwd, "checkout", "-q", "-b", branch)
        guide.expect(f"mud add {name} --git https://example.com/{name}.git")
        guide.git(guide.cwd, "add", "--all")
        guide.git(guide.cwd, "commit", "-q", "-m", name)
        guide.git(guide.cwd, "checkout", "-q", "main")
    guide.run("git merge theirs")
    text = (guide.cwd / "mud.toml").read_text(encoding="utf-8")
    guide.write("mud.toml", re.sub(r"^(<<<<<<<|=======|>>>>>>>).*\n", "", text, flags=re.M))
    guide.shows(guide.expect("mud build", code=2))
    guide.told("git checkout --ours mud.lock")
    guide.expect("mud build")


@entry("A file is in use on Windows")
def in_use(guide, block):
    if not WINDOWS:
        return guide.leave("for Windows")
    import subprocess
    from guide import held
    guide.new("mud new app")
    guide.write("src/main.cpp", "#include <cstdio>\nint main() { std::getchar(); }\n")
    guide.expect("mud build")
    folder = guide.cwd / ".mud" / "build" / "dev"
    if "building `app` failed" in block.text or "cannot remove" in block.text:
        with subprocess.Popen([folder / "bin" / "app.exe"], stdin=subprocess.PIPE, cwd=guide.work) as running:
            guide.write("src/main.cpp", "#include <cstdio>\nint main() { std::getchar(); return 0; }\n")
            guide.shows(guide.expect("mud build" if "building" in block.text else "mud clean", code=True))
            running.stdin.close()
    else:
        guide.append("mud.toml", "[build]\ndefines = [\"NEW=1\"]\n")
        with held(folder / "build.ninja"):
            guide.shows(guide.expect("mud build", code=True))
    guide.expect("mud build")


@entry("A path is too long on Windows")
def too_long(guide, block):
    if not WINDOWS:
        return guide.leave("for Windows")
    guide.new(None)
    parent = 195 - len("\\app\\.mud\\build\\dev")
    while len(str(guide.cwd)) + 30 < parent:
        guide.cwd /= "a-folder-with-a-long-name"
    guide.cwd /= "x" * (parent - 1 - len(str(guide.cwd)))
    guide.cwd.mkdir(parents=True)
    guide.expect("mud new app")
    guide.run("cd app")
    guide.shows(guide.expect("mud build", code=True))


@entry("The folder's name has a `;`")
def semicolon(guide, block):
    guide.new(None, "a;b")
    guide.expect("mud new app")
    guide.run("cd app")
    guide.shows(guide.expect("mud build", code=True))
    guide.new(None, "a &#b é")
    guide.expect("mud new app")
    guide.run("cd app")
    guide.expect("mud build")


@entry("The project builds from old files")
def old_files(guide, block):
    guide.new()
    guide.expect("mud build")
    guide.told("mud clean")
    guide.expect("mud build")


@entry("No compiler found")
def no_compiler(guide, block):
    if not LINUX:
        return guide.leave("Linux is where a compiler can be hidden for one command")
    guide.new()
    tools = guide.root / "tools"
    tools.mkdir()
    for tool in ("git", "curl", "bash", "sh", "tar", "uname"):
        (tools / tool).symlink_to(shutil.which(tool))
    guide.env["PATH"], before = f"{guide.mud.parent}:{tools}", guide.env["PATH"]
    guide.shows(guide.expect("mud build", code=True))
    guide.env["PATH"] = before


@entry("A tool is not installed")
def no_tool(guide, block):
    guide.library("needs", {"needs.c": "", "a.h": "int a;\n"})
    using(guide, "needs", '[dependencies.needs]\ngit = "https://example.com/needs.git"\nbuild = "commands"\n\n'
          '[dependencies.needs.commands]\ntools = ["frobnicate"]\nbuild = [["frobnicate"]]\ninstall = [["frobnicate"]]\n')
    guide.message("error: `<name>` needs `<tool>`, which is not installed", guide.expect("mud build", code=True))


@entry("Not in the index")
def not_in_index(guide, block):
    guide.new()
    guide.shows(guide.expect("mud add png", code=2))
    guide.expect("mud search png", has="libpng")


@entry("The URL belongs to a library of the index")
def url_of_index(guide, block):
    guide.new()
    guide.shows(guide.expect("mud add myfmt --git https://github.com/fmtlib/fmt", code=2))


@entry("The index has a lower version")
def lower_version(guide, block):
    if "`spdlog`" in block.text:
        guide.library("spdlog", {"mud.toml": '[package]\nname = "spdlog"\nversion = "0.1.0"\n\n[dependencies]\nfmt = "99"\n',
                                 "src/a.cpp": "int a() { return 1; }\n"})
        using(guide, "spdlog", '{ git = "https://example.com/spdlog.git" }')
    else:
        using(guide, "fmt", '"99"')
    guide.shows(guide.expect("mud build", code=2))


@entry("Tag not found")
def no_tag(guide, block):
    folder = guide.library("fmt", {"a": ""}, "0.8.0")
    for tag in ("0.10.0", "0.12.0", "1.0.0"):
        guide.git(folder, "tag", tag)
    guide.redirect(folder.as_uri(), "https://github.com/fmtlib/fmt")
    guide.new()
    guide.shows(guide.expect("mud add fmt --git https://github.com/fmtlib/fmt --tag 99.9", code=True))
    del guide.git_settings[folder.as_uri()]
    guide.redirect(guide.server.as_uri() + "/", "https://example.com/")


@entry("The pinned commit cannot be used")
def bad_pin(guide, block):
    folder = guide.library("moved", libs.cmake_library("moved"), "v1")
    first = guide.git(folder, "rev-parse", "HEAD")
    guide.new()
    guide.expect("mud add moved --git https://example.com/moved.git --tag v1")
    guide.library("moved", {"moved.cpp": "#include <moved/moved.hpp>\nint moved() { return 1; }\n"})
    second = guide.git(folder, "rev-parse", "HEAD")
    lock = (guide.cwd / "mud.lock").read_text(encoding="utf-8")
    guide.write("mud.lock", lock.replace(first, second))
    guide.message("which cannot be used", guide.expect("mud build", code=True))
    guide.told("mud update moved", where="mud update <name>")
    guide.expect("mud build")


@entry("A URL with a password")
def password(guide, block):
    guide.new()
    guide.append("mud.toml", '[dependencies]\nfmt = { git = "https://me:secret@github.com/fmtlib/fmt" }\n')
    guide.shows(guide.expect("mud build", code=2))


@entry("An archive unpacks to too much")
def bomb(guide, block):
    files = libs.cmake_library("large")
    guide.archive("large", {**files, "zeros": "0" * (400 << 20)})
    guide.new()
    guide.expect("mud add large --url https://example.com/large.tar.gz")
    guide.message("it unpacks to over 250 times its size", guide.expect("mud build", code=True))
    guide.env["MUD_UNPACK_LIMITS"] = "off"
    guide.expect("mud build")
    del guide.env["MUD_UNPACK_LIMITS"]


@entry("A download breaks off")
def broken_download(guide, block):
    if guide.offline:
        return guide.leave("waits for a minute: played where the network is")
    guide.archive("zlib", libs.cmake_library("zlib"))
    guide.stalled.add("/zlib.tar.gz")
    using(guide, "zlib", f'{{ url = "{guide.url}/zlib.tar.gz", sha256 = "{"0" * 64}" }}')
    guide.shows(guide.expect("mud build", code=True))
    guide.stalled.clear()


@entry("A certificate is not trusted")
def certificate_not_trusted(guide, block):
    return guide.leave("needs a network that replaces certificates: tests/unit/util/fetch_test.cpp")


@entry("`checksum mismatch`")
def mismatch(guide, block):
    guide.archive("tinymath-1.0.0", libs.cmake_library("tinymath"))
    using(guide, "tinymath", f'{{ url = "{guide.url}/tinymath-1.0.0.tar.gz", sha256 = "{"0" * 64}" }}')
    guide.message("checksum mismatch", guide.expect("mud build", code=True))


@entry("The disk is full, or mud's folder cannot be written")
def not_writable(guide, block):
    if WINDOWS or os.geteuid() == 0:
        return guide.leave("no permission stops this user")
    guide.new()
    home = guide.root / "read-only"
    home.mkdir(mode=0o555)
    guide.env["MUD_HOME"] = str(home)
    guide.shows(guide.expect("mud build", code=True))
    home.chmod(0o755)
    guide.expect("mud build")
    del guide.env["MUD_HOME"]


@entry("Installs a shared library")
@entry("No default target to link")
@entry("Installs nothing")
def fails(guide, block):
    failing_library(guide, block)


@entry("No `CMakeLists.txt`")
def no_cmake(guide, block):
    failing_library(guide, block)
    guide.write("mud.toml", plain_manifest(guide, '[dependencies.cdict]\ngit = "https://example.com/cdict.git"\nbuild = "sources"\nsources = { files = ["cdict.c"] }\n'))
    guide.expect("mud build")


@entry("Picked up a file from the machine")
def picked_up(guide, block):
    outside = guide.root / "opt"
    outside.mkdir(exist_ok=True)
    (outside / "outside.h").write_text("#define OUTSIDE 1\n")
    files = libs.cmake_library("sly")
    files["CMakeLists.txt"] += f'target_include_directories(sly PRIVATE "{outside.as_posix()}")\n'
    files["sly.cpp"] += "#include <outside.h>\n"
    guide.library("sly", files)
    using(guide, "sly", '{ git = "https://example.com/sly.git" }')
    guide.message("error: `<name>` picked up <path> from the machine", guide.expect("mud build", code=True))


@entry("Builds on other systems only")
def other_systems(guide, block):
    if WINDOWS:
        return guide.leave("pthreads4w is for Windows")
    files = libs.cmake_library("threaded")
    files["CMakeLists.txt"] = files["CMakeLists.txt"].replace("LANGUAGES CXX)\n", "LANGUAGES CXX)\nfind_package(pthreads4w REQUIRED)\n")
    guide.library("threaded", files)
    using(guide, "threaded", '{ git = "https://example.com/threaded.git" }')
    guide.message("error: `<name>` requires `pthreads4w`, and the index builds `pthreads4w` on windows only",
                  guide.expect("mud build", code=True))


@entry("A recipe is refused")
def refused(guide, block):
    libs.mk(guide)
    guide.library("mk", {"mud-package.toml": 'build = "commands"\n\n[commands]\ntools = ["make"]\nbuild = [["make", "-f", "{source}/Makefile", "SRC={source}"]]\n'
                         'install = [["make", "-f", "{source}/Makefile", "SRC={source}", "PREFIX={prefix}", "install"]]\n'})
    using(guide, "mk", '{ git = "https://example.com/mk.git" }')
    guide.env["MUD_NO_PACKAGE_COMMANDS"] = "1"
    guide.shows(guide.expect("mud build", code=True))
    del guide.env["MUD_NO_PACKAGE_COMMANDS"]
    if not WINDOWS:
        guide.expect("mud build")


@entry("Two libraries ask for a third in different ways")
def different_ways(guide, block):
    for name, tag in (("left", "v1"), ("right", "v2")):
        guide.library(name, {"mud.toml": f'[package]\nname = "{name}"\nversion = "0.1.0"\n\n[dependencies]\ntinymath = {{ git = "https://example.com/tinymath.git", tag = "{tag}" }}\n',
                             "src/a.cpp": f"int {name}() {{ return 1; }}\n"})
    folder = guide.library("tinymath", libs.cmake_library("tinymath") | {"new": ""}, "v1")
    guide.library("tinymath", {"newer": ""}, "v2")
    using(guide, "left", '{ git = "https://example.com/left.git" }\nright = { git = "https://example.com/right.git" }')
    guide.message("ask for <name> in different ways", guide.expect("mud build", code=True))
    guide.append("mud.toml", '[overrides]\ntinymath = { git = "https://example.com/tinymath.git", tag = "v2" }\n')
    guide.expect("mud build")


def cmake_project(guide, name, text, isolated=True):
    guide.new(None, f"cmake-{guide.block.line}/{name}")
    guide.write("CMakeLists.txt", text.replace("NAME", name))
    guide.write("main.cpp", "int main() {}\n")
    if isolated:
        guide.expect("mud init --isolated")


@entry("A required package is missing")
def required(guide, block):
    package, name = ("ZLIB", "viewer") if "`viewer`" in block.text else ("spdlog", "miss")
    if name == "miss" and LINUX and any(os.path.exists(f"/usr/{folder}/cmake/spdlog") for folder in ("lib", "share", "lib/x86_64-linux-gnu")):
        return guide.leave("this machine has spdlog")
    cmake_project(guide, name, f"cmake_minimum_required(VERSION 3.20)\nproject(NAME CXX)\nfind_package({package} REQUIRED)\nadd_executable(NAME main.cpp)\n", name == "viewer")
    guide.shows(guide.expect("mud build", code=True))
    if not guide.offline:
        guide.expect(f"mud add {package.lower()}")
        guide.expect("mud build")


@entry("`mud add` refuses a version")
def refused_version(guide, block):
    machine = guide.root / "old-sfml"
    config = machine / "lib" / "cmake" / "SFML"
    config.mkdir(parents=True)
    (config / "SFMLConfig.cmake").write_text("set(SFML_FOUND TRUE)\n", encoding="utf-8")
    (config / "SFMLConfigVersion.cmake").write_text(  # as CMake writes it for SameMajorVersion
        'set(PACKAGE_VERSION "2.6.2")\nif(PACKAGE_FIND_VERSION_MAJOR STREQUAL "2")\n'
        "  set(PACKAGE_VERSION_COMPATIBLE TRUE)\nendif()\n", encoding="utf-8")
    guide.env["CMAKE_PREFIX_PATH"] = str(machine)
    cmake_project(guide, "game", "cmake_minimum_required(VERSION 3.20)\nproject(NAME CXX)\nfind_package(SFML 2 REQUIRED)\nadd_executable(NAME main.cpp)\n", False)
    guide.expect("mud build")
    guide.shows(guide.expect("mud add sfml", code=True))
    if (guide.cwd / "mud.toml").exists():
        guide.problem("nothing was changed", "there is a mud.toml")


@entry("`Missing` lines")
def missing(guide, block):
    cmake_project(guide, "opt", 'cmake_minimum_required(VERSION 3.20)\nproject(NAME CXX)\nfind_package(OpenSSL)\n'
                  'if(NOT TARGET OpenSSL::SSL)\n  message(FATAL_ERROR "no TLS")\nendif()\nadd_executable(NAME main.cpp)\n')
    guide.shows(guide.expect("mud build", code=True))


@entry("A download was stopped")
def stopped(guide, block):
    cmake_project(guide, "dl", 'cmake_minimum_required(VERSION 3.20)\nproject(NAME CXX)\n'
                  'file(DOWNLOAD https://example.com/file.txt ${CMAKE_BINARY_DIR}/file.txt STATUS status)\n'
                  'if(NOT EXISTS ${CMAKE_BINARY_DIR}/file.txt OR NOT status EQUAL 0)\n  message(FATAL_ERROR "cannot download file.txt")\nendif()\nadd_executable(NAME main.cpp)\n')
    guide.shows(guide.expect("mud build", code=True))


@entry("Something before `project()`")
def before_project(guide, block):
    cmake_project(guide, "early", "cmake_minimum_required(VERSION 3.20)\nfind_package(ZLIB REQUIRED)\nproject(NAME CXX)\nadd_executable(NAME main.cpp)\n")
    guide.shows(guide.expect("mud build", code=True))


@entry("CMake is too old for the project")
def old_cmake(guide, block):
    cmake_project(guide, "newer", "cmake_minimum_required(VERSION 99.0)\nproject(NAME CXX)\nadd_executable(NAME main.cpp)\n")
    guide.message("error: `CMakeLists.txt` requires CMake <version> or newer, and mud's CMake is <version>",
                  guide.expect("mud build", code=True))


@entry("A header of a known library is not found")
def known_header(guide, block):
    guide.new("mud new p1")
    guide.write("src/main.cpp", "#include <fmt/format.h>\nint main() {}\n")
    said = guide.expect("mud build", code=1)
    # The first line is Clang's, and every compiler has its own.
    guide.shows(said, only=lambda line: MACOS or "file not found" not in line)
    if not guide.offline:
        guide.expect("mud add fmt")
        guide.expect("mud build")


@entry("A test has no `main`")
def no_main(guide, block):
    if guide.offline:
        return guide.leave("needs doctest: tests/e2e/test_first_run.py")
    guide.new("mud new p1")
    test = "#include <doctest/doctest.h>\nTEST_CASE(\"adds\") { CHECK(1 + 1 == 2); }\n"
    guide.write("tests/parse.cpp", test)
    guide.expect("mud add doctest --dev")
    # Every linker has words of its own for it.
    guide.shows(guide.expect("mud test", code=1), only=lambda line: "/ld: " not in line)
    guide.write("tests/parse.cpp", "#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n" + test)
    guide.expect("mud test", has="100% tests passed")


@entry("`LNK1104` for a library that is there")
def letters(guide, block):
    if not WINDOWS:
        return guide.leave("for Windows")
    libs.tinymath(guide)
    guide.new("mud new large", where="Meine Übungen")
    guide.write("src/main.cpp", libs.TINYMATH_MAIN)
    guide.append("mud.toml", '[[bin]]\nname = "large"\nmain = "src/main.cpp"\nsources = ["parts/*.cpp"]\n')
    for at in range(120):
        guide.write(f"parts/a_source_with_a_long_name_{at}.cpp", f"int f{at}() {{ return {at}; }}\n")
    guide.env["MUD_HOME"] = str(guide.root / "José" / "mud")
    guide.expect("mud add tinymath --git https://example.com/tinymath.git")
    guide.message("LINK : fatal error LNK1104: cannot open file", guide.expect("mud build", code=1))
    guide.env["MUD_HOME"] = str(guide.root / "plain")
    guide.expect("mud run", has="42")


@entry("`was ended by`")
def ended(guide, block):
    if ("access violation" in block.text) != WINDOWS:
        return guide.leave("for another system")
    guide.new("mud new app")
    guide.write("src/main.cpp", "int main(int count, char**) { volatile int* nowhere = nullptr; return count ? *nowhere : 0; }\n")
    guide.shows(guide.expect("mud run", code=True))


# ---------------------------------------------------------------- other systems


def cross_compiler():
    return LINUX and shutil.which("aarch64-linux-gnu-g++")


@page("docs/cross-platform.md")
def cross_platform(guide):
    for block in guide:
        heading = block.heading
        if heading == "Your own code" and "[lib.windows]" in block.text:
            guide.new("mud new tool")
            guide.append("mud.toml")
            guide.write("src/pipe_win32.cpp", "#include <winsock2.h>\nint pipe_id() { return (int)htonl(0); }\n")
            guide.write("src/pipe_posix.cpp", "#include <unistd.h>\nint pipe_id() { return getpid() == 0; }\n")
            guide.write("src/main.cpp", "int pipe_id();\nint main() { return pipe_id(); }\n")
            guide.expect("mud run")
        elif heading == "Your own code":
            guide.append("mud.toml")
            guide.write("src/main.cpp", "#if defined(__GXX_RTTI) || defined(_WIN32) != defined(NOMINMAX)\n#error not for this system\n#endif\nint pipe_id();\nint main() { return pipe_id(); }\n")
            guide.expect("mud run")
        elif heading == "Libraries of the system":
            guide.new("mud new viewer")
            guide.append("mud.toml")
            guide.write("src/main.cpp", "#include <thread>\n#ifdef __APPLE__\n#include <CoreGraphics/CoreGraphics.h>\nextern \"C\" void* MTLCreateSystemDefaultDevice();\n"
                        "int part() { return MTLCreateSystemDefaultDevice == nullptr; }\n#elif defined(_WIN32)\n#include <winsock2.h>\n"
                        "int part() { return (int)htonl(0); }\n#else\nint part() { return 0; }\n#endif\n"
                        "int main() { int got = 1; std::thread([&] { got = part(); }).join(); return got; }\n")
            guide.expect("mud run", has=", isolated")
        elif heading == "A library on one system only":
            if block.lang == "mud":
                guide.new("mud new crashes")
                guide.play()
            elif block.lang == "toml":
                guide.wrote()
            elif LINUX:
                guide.expect("mud build")
                guide.leave("shows a system that is not Linux")
            else:
                guide.shows(guide.expect("mud build"))
        elif heading == "Different library settings":
            using(guide, "fmt", block.text)
            guide.played()
            guide.expect("mud build")
        elif heading == "Build a library in another way on one system":
            libs.mk(guide)
            using(guide, "mk", block.text, 'extern "C" {\n#include <mk.h>\n}\nint main() { return mk() - 7; }\n')
            guide.played()
            guide.expect("mud run")
        elif heading == "Libraries that exist on some systems":
            if WINDOWS:
                guide.leave("shows a system that is not Windows")
                continue
            guide.new("mud new z")
            guide.expect("mud add pthreads4w")
            guide.play()
        elif heading == "Programs that need no Visual C++ Redistributable":
            guide.new("mud new static")
            guide.expect("mud add fmt")
            guide.append("mud.toml")
            guide.write("src/main.cpp", libs.FMT_MAIN)
            guide.expect("mud run", has="hello from fmt")


@page("docs/cross-compile.md")
def cross_compile(guide):
    for block in guide:
        heading = block.heading
        if heading == "Linux on ARM":
            if block.lang == "cmake":
                documented_packages(guide, "sudo apt install g++-aarch64-linux-gnu")
            if not cross_compiler():
                guide.leave("needs the cross compiler that the page names")
            elif block.lang == "cmake":
                guide.new("mud new crossed")
                guide.write(guide.named())
            elif block.lang == "mud":
                guide.play()
                guide.expect("file .mud/targets/arm64/build/dev/bin/crossed", has="aarch64")
            else:
                guide.append("mud.toml")
                guide.expect("mud build", has="for Linux arm64")
                file = guide.cwd / "cmake" / "arm64.cmake"
                line = 'set(CMAKE_CROSSCOMPILING_EMULATOR "qemu-aarch64;-L;/usr/aarch64-linux-gnu")'
                if f"`{line}`" not in guide.text:
                    guide.problem(line, "the page no longer says this")
                documented_packages(guide, "sudo apt install qemu-user")
                guide.write("cmake/arm64.cmake", file.read_text(encoding="utf-8") + line + "\n")
                guide.expect("mud run", has="Hello from crossed!")
        elif heading == "Android":
            if not guide.env.get("ANDROID_NDK_HOME"):
                guide.leave("needs the NDK")
                continue
            guide.new("mud new phone")
            guide.write(guide.named())
            guide.expect("mud build --toolchain cmake/android.cmake", has="Finished dev for Android")
        elif heading == "WebAssembly":
            if WINDOWS or not guide.env.get("EMSDK"):
                guide.leave("needs the Emscripten SDK, and a shell that has $EMSDK")
                continue
            guide.new("mud new web")
            guide.played()
            guide.expect(block.text.strip(), has="Hello from web!")
        elif heading == "Windows on ARM":
            if not WINDOWS:
                guide.leave("for Windows")
                continue
            guide.new("mud new armed")
            guide.write(guide.named())
            guide.expect("mud build --toolchain cmake/windows-arm64.cmake", has="Finished dev for Windows")
        elif heading == "Programs that your build runs":
            if not cross_compiler():
                guide.leave("needs the cross compiler that the page names")
            elif block.lang == "cmake":
                guide.new(None, "motto")
                shutil.copytree(REPO / "tests" / "fixtures" / "generators" / "motto-fmt", guide.cwd, dirs_exist_ok=True)
                guide.write("build.cmake")
                toolchain = next(block.text for block in guide.blocks if block.text.startswith("# cmake/arm64.cmake"))
                guide.write("cmake/arm64.cmake", toolchain)
            else:
                guide.play()
        elif heading == "Older Macs, and both kinds of Mac":
            if not MACOS:
                guide.leave("for macOS")
                continue
            guide.new("mud new older")
            guide.append("mud.toml")
            guide.expect("mud build")
            guide.expect("otool -l .mud/build/dev/bin/older", has="minos 13.0")
            line = 'CMAKE_OSX_ARCHITECTURES = "arm64;x86_64"'
            if f"`{line}`" not in guide.text:
                guide.problem(line, "the page no longer says this")
            guide.new("mud new both")
            guide.append("mud.toml", f"[cmake]\noptions = {{ {line} }}\n")
            guide.expect("mud build")
            guide.expect("lipo -archs .mud/build/dev/bin/both", has="x86_64 arm64")


@page("docs/compilers.md")
def compilers(guide):
    for block in guide:
        guide.new()
        if block.lang == "sh":
            if not shutil.which("g++-14"):
                guide.leave("needs GCC 14")
                continue
        elif WINDOWS and not os.path.exists("C:/Program Files/LLVM/bin/clang-cl.exe"):
            guide.leave("needs LLVM")
            continue
        elif WINDOWS:
            out, _ = guide.run(block.text.strip())
            if "STL1000" in out:
                guide.leave("this machine's Clang is too old for its Visual Studio, as the page says one can be")
                continue
        guide.sh()


@page("docs/continuous-integration.md")
def continuous_integration(guide):
    """The steps of the page's workflow that are commands, in its order, for this system."""
    import workflow_yaml
    for block in guide:
        if block.heading != "A GitHub Actions workflow":
            guide.leave("needs somebody's token")
            continue
        guide.played()
        workflow = workflow_yaml.read(block.text)
        guide.new(None, "runner")
        shutil.copytree(REPO / "examples" / "word-count", guide.cwd / "project")
        guide.git(guide.cwd / "project", "init", "-q")
        guide.git(guide.cwd / "project", "add", "--all")
        guide.env.update(MUD_VERSION=workflow["env"]["MUD_VERSION"], MUD_DOWNLOAD_URL=workflow["env"]["MUD_DOWNLOAD_URL"],
                         MUD_HOME=str(guide.cwd / "mud-home"), GITHUB_PATH=str(guide.cwd / "path"))
        for step in workflow["jobs"]["test"]["steps"]:
            if "run" not in step or ("Windows" in step.get("if", "") and (step["if"] == "runner.os == 'Windows'") != WINDOWS):
                continue
            guide.cwd = guide.work / "runner" / step.get("working-directory", "")
            guide.expect(str(step["run"]).strip())
            if (guide.work / "runner" / "path").exists():
                raw = (guide.work / "runner" / "path").read_bytes()
                added = raw.decode("utf-16" if raw[:2] == b"\xff\xfe" else "utf-8").split()
                guide.env["PATH"] = os.pathsep.join(added) + os.pathsep + guide.env["PATH"]
                (guide.work / "runner" / "path").unlink()


@page("docs/examples.md")
def examples(guide):
    for _ in guide:
        guide.play()


# ---------------------------------------------------------------- the examples, by their own pages


# The first build of one of these takes minutes.
LARGE = {f"examples/{name}/README.md" for name in
         ("drogon-api", "engine-start", "game-loop", "http-client", "imgui-app", "protobuf-messages")}


# A line of an example's page that is another elsewhere, as the page says: whether this is the
# system that it shows, and what is in the line.
OF_ONE_SYSTEM = {"http-client": (not WINDOWS, "TLS from "), "engine-start": (WINDOWS, "Direct3D: ")}
NO_LIBRARIES = {"cpp23", "generated-source", "two-tools"}


def example(name):
    def play(guide):
        folder = guide.new(None, name)
        shutil.copytree(REPO / "examples" / name, folder, dirs_exist_ok=True)
        if name == "existing-cmake":
            machine_zlib(guide)
        if name == "drogon-api":
            documented_packages(guide, "sudo apt install uuid-dev")
        for block in guide:
            if block.lang == "sh" and "curl" in block.text:
                with guide.background("mud run", "http://127.0.0.1:8080/notes"):
                    guide.sh()
            elif block.lang == "sh" and not LINUX:
                guide.leave("for Linux")
            elif block.lang == "sh":
                guide.sh()
            elif name == "existing-cmake" and "mud init --isolated" in block.text:
                # Instead of the step before: the project as it was.
                for file in ("mud.toml", "mud.lock"):
                    (folder / file).unlink()
                guide.play()
            else:
                if name == "http-client" and "fmtlib/fmt" in block.text:
                    out, _ = guide.run("mud run -- fmtlib/fmt")
                    if "rate limit exceeded" in out:
                        guide.leave("GitHub answers no more questions from this machine's address")
                        continue
                system, part = OF_ONE_SYSTEM.get(name, (True, None))
                guide.play(only=lambda line: system or part not in line)
    return play


for folder in sorted((REPO / "examples").iterdir()):
    if folder.is_dir():
        PAGES[f"examples/{folder.name}/README.md"] = (example(folder.name), folder.name not in NO_LIBRARIES)
