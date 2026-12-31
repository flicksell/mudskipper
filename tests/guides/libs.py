"""The libraries and projects that the pages name and that are nobody's: each as small as can be."""

import shutil

FMT_MAIN = '#include <fmt/core.h>\n\nint main() {\n  fmt::print("hello from fmt {}\\n", FMT_VERSION);\n}\n'

VIEWER = """cmake_minimum_required(VERSION 3.20)
project(viewer VERSION 1.0 LANGUAGES CXX)

find_package(ZLIB REQUIRED)

add_executable(viewer main.cpp)
target_link_libraries(viewer PRIVATE ZLIB::ZLIB)
"""


def cmake_library(name, targets=("",), kind="", options="", install=True):
    """A library as most are: a package of its own name with one target, or several."""
    text = f"cmake_minimum_required(VERSION 3.20)\nproject({name} VERSION 1.0.0 LANGUAGES CXX)\n{options}"
    files = {}
    for target in targets:
        target = target or name
        text += (f"add_library({target} {kind} {target}.cpp)\n"
                 f"add_library({name}::{target} ALIAS {target})\n"
                 f"target_include_directories({target} PUBLIC $<BUILD_INTERFACE:${{CMAKE_CURRENT_SOURCE_DIR}}/include> $<INSTALL_INTERFACE:include>)\n")
        files[f"{target}.cpp"] = f'#include <{name}/{target}.hpp>\nint {target}() {{ return 42; }}\n'
        files[f"include/{name}/{target}.hpp"] = f"#pragma once\nint {target}();\n"
    if install:
        names = " ".join(target or name for target in targets)
        text += (f"install(TARGETS {names} EXPORT {name}-config RUNTIME DESTINATION bin ARCHIVE DESTINATION lib LIBRARY DESTINATION lib)\n"
                 f"install(DIRECTORY include/ DESTINATION include)\n"
                 f"install(EXPORT {name}-config NAMESPACE {name}:: DESTINATION lib/cmake/{name})\n")
    files["CMakeLists.txt"] = text
    return files


TINYMATH_MAIN = '#include <cstdio>\n#include <tinymath/tinymath.hpp>\nint main() { std::printf("%d\\n", tinymath()); }\n'


def tinymath(guide, more=""):
    files = cmake_library("tinymath")
    files["tinymath.cpp"] += more
    guide.library("tinymath", files, None if more else "v1.0.0")
    return files


def viewer(guide):
    """In a folder of its own, a project with its own CMake files and nothing of mud's."""
    for path in list(guide.cwd.iterdir()):
        if path.is_dir():
            shutil.rmtree(path)
        else:
            path.unlink()
    guide.write("CMakeLists.txt", VIEWER)
    guide.write("main.cpp", VIEWER_MAIN)

VIEWER_MAIN = '#include <cstdio>\n#include <zlib.h>\nint main() { std::printf("zlib %s\\n", zlibVersion()); }\n'

BREWED = """cmake_minimum_required(VERSION 3.20)
project(brewed LANGUAGES C)

find_package(PNG REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(ZSTD REQUIRED IMPORTED_TARGET libzstd)

add_executable(brewed main.c)
target_link_libraries(brewed PRIVATE PNG::PNG ZLIB::ZLIB PkgConfig::ZSTD)
"""
BREWED_MAIN = """#include <png.h>
#include <stdio.h>
#include <zlib.h>
#include <zstd.h>

int main(void) { printf("%u %s %s\\n", (unsigned)png_access_version_number(), zlibVersion(), ZSTD_versionString()); }
"""

PORTED = """cmake_minimum_required(VERSION 3.20)
project(ported LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(fmt CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
add_executable(ported main.cpp)
target_link_libraries(ported PRIVATE fmt::fmt nlohmann_json::nlohmann_json)
"""
PORTED_MAIN = '#include <fmt/core.h>\n#include <nlohmann/json.hpp>\nint main() { fmt::print("hello from fmt {}\\n", nlohmann::json(FMT_VERSION).dump()); }\n'

FC = """cmake_minimum_required(VERSION 3.20)
project(fc LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(tinymath GIT_REPOSITORY https://example.com/tinymath.git GIT_TAG v1.0.0)
FetchContent_MakeAvailable(tinymath)
add_executable(fc main.cpp)
target_link_libraries(fc PRIVATE tinymath::tinymath)
"""


def shlib(guide):
    guide.library("shlib", cmake_library("shlib", kind="${SHLIB_KIND}", options=(
        'option(SHLIB_DYNAMIC "A shared library" ON)\nset(SHLIB_KIND STATIC)\nif(SHLIB_DYNAMIC)\n  set(SHLIB_KIND SHARED)\nendif()\n')))


def multi(guide):
    guide.library("multi", cmake_library("multi", targets=("alpha", "beta")))


def noinst(guide):
    guide.library("noinst", cmake_library("noinst", install=False))


CDICT = {"cdict.c": '#include "cdict.h"\nint cdict(void) { return 7; }\n', "cdict.h": "int cdict(void);\n"}


def cdict(guide, tag=None):
    guide.library("cdict", CDICT, tag)


def greeter_files(name):
    """One that needs what nobody wants, and installs itself only when it is told to."""
    upper = name.upper()
    files = cmake_library(name, targets=("core", "extra"), options=(
        f'option({upper}_WITH_ICU "Use ICU" ON)\noption({upper}_INSTALL "Install it" OFF)\n'
        f'if({upper}_WITH_ICU)\n  find_package(ICU REQUIRED COMPONENTS uc)\nendif()\n'))
    if name != "greeter":
        files["CMakeLists.txt"] = files["CMakeLists.txt"].replace(f"_WITH_ICU \"Use ICU\" ON", "_WITH_ICU \"Use ICU\" OFF")
    at = files["CMakeLists.txt"].index("install(TARGETS")
    files["CMakeLists.txt"] = files["CMakeLists.txt"][:at] + f"if({upper}_INSTALL)\n" + files["CMakeLists.txt"][at:] + "endif()\n"
    return files


def greeter(guide):
    guide.library("greeter", greeter_files("greeter"), "v1.0.0")


CONFIGURE = r"""#!/bin/sh
prefix=/usr/local
for given in "$@"; do
  case $given in --prefix=*) prefix=${given#--prefix=} ;; esac
done
here=$(cd "$(dirname "$0")" && pwd)
printf 'all: liboldlib.a\nliboldlib.a:\n\t%s %s -c %s/oldlib.c -o oldlib.o\n\tar rcs liboldlib.a oldlib.o\ninstall: all\n\tmkdir -p $(DESTDIR)%s/lib $(DESTDIR)%s/include\n\tcp liboldlib.a $(DESTDIR)%s/lib\n\tcp %s/oldlib.h $(DESTDIR)%s/include\n' \
  "${CC:-cc}" "$CFLAGS" "$here" "$prefix" "$prefix" "$prefix" "$here" "$prefix" > Makefile
"""


def oldlib(guide):
    files = {"configure": CONFIGURE, "oldlib.c": "int oldlib(void) { return 7; }\n", "oldlib.h": "int oldlib(void);\n"}
    guide.archive("oldlib-1.0", files, programs=("configure",))


def mk(guide):
    guide.library("mk", {
        "mk.c": "int mk(void) { return 7; }\n", "mk.h": "int mk(void);\n",
        "Makefile": ("libmk.a: $(SRC)/mk.c\n\t$(CC) $(CFLAGS) -c $(SRC)/mk.c -o mk.o\n\t$(AR) rcs libmk.a mk.o\n"
                     "install:\n\tmkdir -p $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include\n"
                     "\tcp libmk.a $(DESTDIR)$(PREFIX)/lib\n\tcp $(SRC)/mk.h $(DESTDIR)$(PREFIX)/include\n")}, "v1.0")
