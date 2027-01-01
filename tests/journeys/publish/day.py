"""A library of one's own, installed for people who do not use `mud`: with CMake, and with make and pkg-config."""

import os
import shutil

from person import WINDOWS

PACKED = """#pragma once

#include <trail/trail.hpp>

namespace trail {
std::size_t packed_size(const std::vector<Step>& steps);
}  // namespace trail
"""
EXPORTS = "set_target_properties(trail PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)\n"


class Walker:
    """A colleague with a CMake project and a Makefile, and without `mud`."""

    def __init__(self, me):
        self.me = me
        self.folder = me.cwd / "walker"
        for name in ("main.cpp", "CMakeLists.txt", "Makefile"):
            me.write(f"walker/{name}", (me.files / "walker" / name).read_text(encoding="utf-8"))
        self.cmake = shutil.which("cmake")

    def there(self, *commands):
        """Types commands in the colleague's folder, where CMake is installed."""
        me, before, path = self.me, self.me.cwd, self.me.env["PATH"]
        me.cd(self.folder)
        me.env["PATH"] = f"{os.path.dirname(self.cmake)}{os.pathsep}{path}"
        for line, expected in commands:
            me.run(line, **expected)
        me.env["PATH"] = path
        me.cd(before)

    def with_cmake(self, where, build, says, profile="Release", configure=None, path=None):
        """The project built against the library in `where`."""
        kept = self.me.env["PATH"]
        if path:  # Windows finds a DLL along PATH
            self.me.env["PATH"] = f"{path};{kept}"
        program = f"{build}/{profile}/walker" if WINDOWS else f"{build}/walker"
        option = "" if WINDOWS else f" -DCMAKE_BUILD_TYPE={profile}"
        self.there((f'cmake -S . -B {build}{option} "-DCMAKE_PREFIX_PATH={where}"', configure or {}))
        if not configure:
            # Visual Studio does not look again at libraries in the folder for temporary files, where all
            # of this is.
            again = " --clean-first" if WINDOWS else ""
            self.there((f"cmake --build {build} --config {profile}{again}", {}), (self.me.typed(program), {"has": [says]}))
        self.me.env["PATH"] = kept

    def with_make(self, where, says, library_path=False):
        if WINDOWS:  # no make, and no pkg-config
            return
        self.me.env["PKG_CONFIG_PATH"] = f"{where}/lib/pkgconfig"
        run = {"has": [says]}
        self.there(("rm -f walker && make", {}), ("pkg-config --modversion trail", {"has": ["0."]}),
                   (f"LD_LIBRARY_PATH='{where}/lib' DYLD_LIBRARY_PATH='{where}/lib' ./walker" if library_path else "./walker", run))
        del self.me.env["PKG_CONFIG_PATH"]


def play(me):
    walker = Walker(me)
    says = "2 steps, 10 km"
    me.run("mud new trail --lib")
    me.cd("trail")
    for made in [*(me.cwd / "src").glob("*"), *(me.cwd / "tests").glob("*"), *(me.cwd / "include").rglob("*.hpp")]:
        me.delete(made.relative_to(me.cwd).as_posix())
    me.take("include/trail/trail.hpp", "src/trail.cpp", "tests/trail.cpp")
    me.write("LICENSE", "Do what you like with it.\n")
    me.run("mud test", has=["100% tests passed"])
    me.run("mud install", code=2, has=["--prefix"])
    me.run("mud install --prefix dist --release", code=range(0, 3))
    me.run("mud install --prefix dist", has=["Finished release", "Installing `trail`", "Installing lib/cmake/trail/",
                                            "Installing lib/pkgconfig/trail.pc",
                                            "Installing include/trail/", "share/licenses/"])
    dist = (me.cwd / "dist").as_posix()
    walker.with_cmake(dist, "build", says)
    walker.with_make(dist, says)

    # A debug build, which Visual C++ wants a library of its own for.
    walker.with_cmake(dist, "build-debug", says, profile="Debug", configure={"code": {0, 1}} if WINDOWS else None)
    if WINDOWS:
        walker.there(("cmake --build build-debug --config Debug", {"code": 1, "has": ["trail"]}))
    me.run("mud install --prefix dist --profile dev", has=["Finished dev", "Installing lib/"])
    walker.with_cmake(dist, "build-debug", says, profile="Debug")
    walker.with_cmake(dist, "build", says)
    walker.with_make(dist, says)

    # The folder is moved to where the colleague wants it, with a space in its name.
    elsewhere = me.cwd.parent / "their libraries"
    shutil.copytree(me.cwd / "dist", elsewhere)
    shutil.rmtree(me.cwd / "dist")
    me.say(f"\n(moves dist to {elsewhere})")
    walker.with_cmake(elsewhere.as_posix(), "build-moved", says)
    me.run("mud build", has=["Finished dev"])
    me.run("git init -q -b main")
    me.run("mud install --prefix dist", has=["Installing `trail`"])
    me.write(".gitignore", (me.cwd / ".gitignore").read_text(encoding="utf-8") + "dist/\n")
    me.run("git status --short", has=["mud.toml"], lacks=["dist"])

    # A fix, and then a new version.
    me.edit("src/trail.cpp", '" km"', '" kilometres"')
    me.edit("mud.toml", 'version = "0.1.0"', 'version = "0.1.1"')
    me.run("mud install --prefix dist", has=["Installing `trail`"])
    walker.with_cmake(dist, "build", "2 steps, 10 kilometres")
    me.edit("mud.toml", 'version = "0.1.1"', 'version = "0.2.0"')
    me.run("mud install --prefix dist", has=["Installing `trail`"])
    walker.with_cmake(dist, "build-02", "", configure={"code": 1, "has": ["trail", "0.2.0"]})
    me.edit("mud.toml", 'version = "0.2.0"', 'version = "0.1.2"')

    # As a shared library.
    me.write("mud.toml", (me.cwd / "mud.toml").read_text(encoding="utf-8") + '\n[lib]\ntype = "shared"\n')
    me.write("build.cmake", EXPORTS)
    me.run("mud test", has=["100% tests passed"])
    me.run("mud install --prefix shared", has=["Installing `trail`", "trail.dll" if WINDOWS else "libtrail"])
    shared = (me.cwd / "shared").as_posix()
    walker.with_cmake(shared, "build-shared", "10 kilometres", path=me.cwd / "shared" / "bin")
    walker.with_make(shared, "10 kilometres", library_path=True)
    me.edit("mud.toml", '\n[lib]\ntype = "shared"\n', "")
    me.run("mud test", has=["100% tests passed"])

    # It uses another library from now on, which its people have to have.
    me.run("mud add zlib", has=["Adding zlib"])
    me.write("include/trail/packed.hpp", PACKED)
    me.take("src/packed.cpp")
    me.run("mud install --prefix dist", has=["Installing include/trail/"])
    walker.with_cmake(dist, "build-zlib", "", configure={"code": {0, 1}, "has": ["ZLIB"]} if WINDOWS else {"code": {0, 1}})
    if not WINDOWS:
        walker.there(("cmake --build build-zlib && ./build-zlib/walker", {"has": ["10 kilometres"]}))
        walker.with_make(dist, "10 kilometres")

    # Places that need care.
    me.env["DESTDIR"] = "stage"
    me.say("\n(sets DESTDIR to stage)")
    me.run("mud install --prefix C:/trail" if WINDOWS else "mud install --prefix /usr/local", has=["DESTDIR"])
    del me.env["DESTDIR"]
    if not (me.cwd / "stage" / "trail" if WINDOWS else me.cwd / "stage" / "usr" / "local").is_dir():
        me.problem("mud install", "DESTDIR: the files are not where the page says")
    if not WINDOWS:
        me.run("mud install --prefix /usr/trail", code=1, has=["/usr/trail", "DESTDIR"])
    me.cd("src")
    me.run("mud install --prefix ../from-src", has=["from-src"])
    me.cd("..")
    if not (me.cwd / "from-src" / "include").is_dir():
        me.problem("mud install --prefix ../from-src", "the folder is not where it was typed")
    me.cd("..")
    me.run("mud -C trail install --prefix from-above", has=["from-above"])
    me.say(f"\n(from-above is here: {(me.cwd / 'from-above').is_dir()}, in trail: {(me.cwd / 'trail' / 'from-above').is_dir()})")
    me.cd("trail")

    # A header that is gone from the library.
    me.delete("include/trail/packed.hpp")
    me.delete("src/packed.cpp")
    me.run("mud remove zlib", has=["Removing zlib"])
    me.run("mud install --prefix dist", has=["Installing include/trail/ (1 file)"])
    me.say(f"\n(dist has: {sorted(path.relative_to(me.cwd / 'dist').as_posix() for path in (me.cwd / 'dist').rglob('*') if path.is_file())})")
    walker.with_cmake(dist, "build-last", "10 kilometres")
    me.run("mud clean")
    me.run("mud build", has=["Finished dev"])
    me.run("mud test", has=["100% tests passed"])

    # One that is only headers, and one in a workspace that uses it.
    me.cd("..")
    (me.cwd / "maps").mkdir()
    me.cd("maps")
    me.write("mud.toml", '[workspace]\nmembers = ["units", "map", "draw"]\n')
    me.run("mud new units --lib")
    me.run("mud new map --lib")
    me.run("mud new draw")
    me.delete("units/src/units.cpp")
    me.delete("units/tests/add.cpp")
    me.write("units/include/units/units.hpp", "#pragma once\nnamespace units {\ninline double miles(double km) { return km / 1.609344; }\n}\n")
    me.run("mud add units -p map", has=["Adding units"])
    me.run("mud add map -p draw", has=["Adding map"])
    me.run("mud build", has=["Finished dev"])
    me.run("mud install --prefix out", code=range(0, 3))
    me.run("mud install -p map --prefix out-map", has=["Installing `map`", "units"])
    me.run("mud install -p draw --prefix out-draw", has=["Installing bin/draw"])
    me.run(me.typed("out-draw/bin/draw"), has=["Hello from draw!"])
