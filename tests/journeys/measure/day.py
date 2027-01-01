"""A library for other people: folders with names of its own, a test for each file, and then a project that has
only what was installed, with CMake and with pkg-config."""

import os
import shutil
import subprocess

from person import WINDOWS

LIB = """
[lib]
sources = ["core/*.cpp", "!core/*_bench.cpp"]
include = ["headers"]
private-include = ["extern"]
"""
CHECKS = """
[[test]]
main = "checks/*.cpp"
"""
CONSUMER = """cmake_minimum_required(VERSION 3.20)
project(other CXX)
find_package(measure {version} REQUIRED)
add_executable(other main.cpp)
target_link_libraries(other PRIVATE measure::measure)
"""
SAYS = "30.48 m with measure 0.3.0"


def manifest(me):
    return (me.cwd / "mud.toml").read_text(encoding="utf-8")


def play(me):
    me.run("mud new measure --lib")
    me.cd("measure")
    created = manifest(me)
    me.run("mud test", has=["100% tests passed"])
    shutil.rmtree(me.cwd / "src")
    shutil.rmtree(me.cwd / "tests")
    shutil.rmtree(me.cwd / "include")
    me.say("\n(deletes src, tests and include, which mud new made)")
    me.take("headers/measure/length.hpp", "headers/measure/version.h.in", "extern/factors.h", "core/length.cpp",
            "core/length_bench.cpp", "checks/feet.cpp", "checks/text.cpp")

    me.run("mud build", code=range(0, 3))  # nothing says where the files are
    me.write("mud.toml", created + LIB.replace("core/*.cpp", "cor/*.cpp") + CHECKS)
    me.run("mud build", code=2, has=["cor/*.cpp"])
    me.write("mud.toml", created + LIB.replace(', "!core/*_bench.cpp"', "") + CHECKS)
    me.run("mud build", code=1)
    me.write("mud.toml", created + LIB + CHECKS)
    me.run("mud build", code=1, has=["fmt/format.h", "mud add"])
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud build", code=1, has=["doctest/doctest.h", "mud add doctest --dev"])
    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.run("mud test", has=["100% tests passed", "feet", "text"])
    me.edit("mud.toml", '"0.1.0"', '"0.3.0"')
    me.run("mud test", has=["100% tests passed"])

    # A file more, a file that is no test, and one that is taken away.
    me.write("checks/zero.cpp", (me.files / "checks/feet.cpp").read_text(encoding="utf-8")
             .replace("ten feet", "nothing").replace("feet(10)", "feet(0)").replace("3.048", "0"))
    me.run("mud test", has=["100% tests passed", "zero"])
    me.write("checks/shared.cpp", "int shared() { return 1; }\n")
    me.run("mud test", code=1, has=["shared", "main"])
    me.rename("checks/shared.cpp", "checks/shared.hpp")
    me.run("mud test", has=["100% tests passed"], lacks=["shared"])
    me.delete("checks/zero.cpp")
    me.run("mud test", has=["100% tests passed", "feet"], lacks=["zero"])
    me.edit("mud.toml", 'main = "checks/*.cpp"', 'name = "checks"\nmain = "checks/*.cpp"')
    me.run("mud test", code=2, has=["name"])
    me.edit("mud.toml", 'name = "checks"\nmain = "checks/*.cpp"', 'main = "check/*.cpp"')
    me.run("mud test", code=2, has=["check/*.cpp"])
    me.edit("mud.toml", 'main = "check/*.cpp"', 'main = "checks/*.cpp"')

    # Installed, and looked at.
    me.run("mud install --prefix ../given", has=["Installing include/measure/ (2 files)", "lib/cmake/measure/"])
    given = me.cwd.parent / "given"
    if (given / "include/factors.h").exists() or (given / "include/measure/version.h.in").exists():
        me.problem("mud install", "what belongs to the library alone is given away")
    me.say((given / "include/measure/version.h").read_text(encoding="utf-8"))

    # The other project has CMake and no mud. It needs fmt, as the page says.
    (me.cwd.parent / "other").mkdir()
    me.cd("../other")
    me.take("main.cpp", version="other")
    me.write("CMakeLists.txt", CONSUMER.format(version="0.4"))
    path = me.env["PATH"]
    me.env["PATH"] = f"{os.path.dirname(shutil.which('cmake'))}{os.pathsep}{path}"
    config = " --config Release" if WINDOWS else ""
    prefix = (me.cwd.parent / "given").as_posix()
    me.run(f'cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH={prefix}"', code=1, has=["0.3.0"])
    me.write("CMakeLists.txt", CONSUMER.format(version="0.3"))
    me.run(f'cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH={prefix}"', code={0, 1}, has=[])  # 0 where the machine has fmt
    fmt_from_source(me)
    me.run(f'cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH={prefix};{(me.cwd.parent / "fmt").as_posix()}"')
    me.run(f"cmake --build build{config}")
    me.run(me.typed("build/Release/other" if WINDOWS else "build/other"), has=[SAYS])
    me.env["PATH"] = path
    if not WINDOWS and shutil.which("pkg-config"):
        me.env["PATH"] = f"{path}{os.pathsep}{os.path.dirname(shutil.which('pkg-config'))}"
        me.env["PKG_CONFIG_PATH"] = f"{prefix}/lib/pkgconfig:{(me.cwd.parent / 'fmt' / 'lib' / 'pkgconfig').as_posix()}"
        me.run("pkg-config --modversion measure", has=["0.3.0"])
        me.run("pkg-config --cflags --libs measure", has=["-lmeasure", "-lfmt"])
        me.run("c++ main.cpp $(pkg-config --cflags --libs measure) -o plain && ./plain", has=[SAYS])
        del me.env["PKG_CONFIG_PATH"]
        me.env["PATH"] = path

    # A second version over the first, with a header less.
    me.cd("../measure")
    me.write("headers/measure/area.hpp", "#pragma once\nnamespace measure { struct Area { double value; }; }\n")
    me.run("mud install --prefix ../given", has=["(3 files)"])
    me.delete("headers/measure/area.hpp")
    me.edit("mud.toml", '"0.3.0"', '"0.4.0"')
    me.run("mud install --prefix ../given", has=["(2 files)"])
    if (given / "include/measure/area.hpp").exists():
        me.problem("mud install --prefix ../given", "the header that was deleted is still given away")
    me.run("mud install --prefix ../given --profile dev", has=["Finished dev"])
    me.edit("mud.toml", '"0.4.0"', '"0.3.0"')

    # And somebody with mud.
    me.cd("..")
    me.run("mud new withmud")
    me.cd("withmud")
    me.write("src/main.cpp", (me.files / "other/main.cpp").read_text(encoding="utf-8"))
    me.run("mud build", code=1, has=["measure/length.hpp"])
    me.run("mud add measure --path ../measure", has=["Adding measure"])
    me.run("mud run", has=[SAYS])
    me.cd("../measure")
    me.edit("core/length.cpp", "{:.2f} m", "{:.1f} m")
    me.cd("../withmud")
    me.run("mud run", has=["30.5 m with measure 0.3.0"])
    me.cd("../measure")
    me.edit("core/length.cpp", "{:.1f} m", "{:.2f} m")

    # Shared instead of static.
    me.edit("mud.toml", "[lib]\n", '[lib]\ntype = "dynamic"\n')
    me.run("mud build", code=2, has=["shared"])
    me.edit("mud.toml", 'type = "dynamic"', 'type = "shared"')
    me.write("build.cmake", "set_target_properties(measure PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)\n")
    me.run("mud test", has=["100% tests passed"])
    me.run("mud install --prefix ../shared", has=["measure"])
    me.ends_the_day(["fmt", "doctest"])


def fmt_from_source(me):
    """The person has fmt already: built with CMake from the source that mud fetched, and put into a folder."""
    source = me.cwd.parent / "fmt-source"
    subprocess.run([shutil.which("git"), "clone", "-q", "--depth", "1", "--branch", "12.2.1",
                    "https://github.com/fmtlib/fmt", str(source)], check=True)
    for step in (["-S", str(source), "-B", str(source / "b"), "-DFMT_TEST=OFF", "-DFMT_DOC=OFF",
                  "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_INSTALL_PREFIX={me.cwd.parent / 'fmt'}", "-DCMAKE_INSTALL_LIBDIR=lib"],
                 ["--build", str(source / "b"), "--config", "Release", "-j", "3"],
                 ["--install", str(source / "b"), "--config", "Release"]):
        subprocess.run([shutil.which("cmake"), *step], check=True, stdout=subprocess.DEVNULL)
    me.say("\n(has fmt 12.2.1 in ../fmt, built with CMake alone)")
