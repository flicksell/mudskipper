"""A small game: a window, a folder of levels, an icon, a log in dev builds only, and then the folder that is given
to a friend. GitHub's Linux machine has no screen: the game says so and goes on."""

import os
import shutil
import struct
import zlib

from person import SYSTEM, WINDOWS

PACKAGES = "sudo apt-get install -y xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev"
GAME = """
[[bin]]
name = "Comet"
main = "src/main.cpp"
gui = true
files = ["assets"]
"""
LINKS = """
[bin.windows]
links = ["winmm"]

[bin.macos]
links = ["-framework CoreAudio"]

[bin.linux]
links = ["dl"]
"""
FIRST = "First light: 2 comets"


def icns(size=128):
    """A Mac's icon file with one picture."""
    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = (b"\0" + b"\x30\x90\xf0\xff" * size) * size
    png = (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
           + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b""))
    picture = b"ic07" + struct.pack(">I", len(png) + 8) + png
    return b"icns" + struct.pack(">I", len(picture) + 8) + picture


def ico(size=32):
    """An icon file of Windows with one picture of one colour."""
    pixels = b"\x30\x90\xf0\xff" * size * size + b"\0" * (4 * size)
    header = struct.pack("<IiiHHIIiiII", 40, size, 2 * size, 1, 32, 0, len(pixels), 0, 0, 0, 0)
    return (struct.pack("<HHH", 0, 1, 1)
            + struct.pack("<BBBBHHII", size, size, 0, 0, 1, 32, len(header) + len(pixels), 22) + header + pixels)


def manifest(me):
    return (me.cwd / "mud.toml").read_text(encoding="utf-8")


def picture(me, name, data):
    (me.cwd / name).parent.mkdir(parents=True, exist_ok=True)
    (me.cwd / name).write_bytes(data)
    me.say(f"\n(saves {name} from a drawing program)")


def game(folder):
    """The installed game, without what it is called on each system."""
    return f"{folder}/Comet.app/Contents/MacOS/Comet" if SYSTEM == "macos" else f"{folder}/bin/Comet"


def start(me, program, has, lacks=()):
    """Started as from its icon: on Windows nothing waits for such a program but what is told to."""
    shown = me.typed(program)
    me.run(f'Start-Process -Wait "{shown}"' if WINDOWS else f'"{shown}"')
    me.run("cat score.txt", has=has, lacks=lacks)
    me.delete("score.txt")


def beside(me, folder):
    """What is there, for the reader of the transcript."""
    files = sorted(path.relative_to(me.cwd / folder).as_posix() for path in (me.cwd / folder).rglob("*") if path.is_file())
    me.say(f"\n({folder} has: {', '.join(files)})")
    return files


def play(me):
    if not os.environ.get("GITHUB_ACTIONS"):
        me.env["COMET_BLIND"] = "1"  # no window on the machine of somebody who works
    me.run("mud new Comet", code=2, has=["lower-case"])
    me.run("mud new comet")
    me.cd("comet")
    created = manifest(me)
    me.run("mud search window", has=["glfw"])
    me.run("mud info glfw", has=["glfw"])
    me.run("mud add glfw", has=["Adding glfw"])
    me.take("src/main.cpp", "src/level.hpp", "src/level.cpp", "assets/level1.txt")
    libraries = manifest(me)[len(created):]
    if SYSTEM == "linux":
        me.run("mud build", code=1, has=["sudo apt", "xorg-dev"])
        me.run(f"sudo apt-get update -qq && {PACKAGES} -qq")
    me.run("mud build", has=["Finished dev", "isolated"])
    me.run("mud run", code=4)  # the levels are not beside it yet

    # The slips on the way to a game with a window.
    me.write("mud.toml", created + libraries + 'files = ["assets"]\n')
    me.run("mud build", code=2, has=["files", "further up"])
    me.write("mud.toml", created.rstrip("\n") + "\ngui = true\n" + libraries)
    me.run("mud build", code=2, has=["gui", "[[bin]]"])
    for wrong, has in (('file = ["assets"]', "files"), ('files = ["asset"]', "asset"), ('files = ["assets/*"]', "folder"),
                       ('files = "assets"', "array")):
        me.write("mud.toml", created + GAME.replace('files = ["assets"]', wrong) + libraries)
        me.run("mud build", code=2, has=[has])
    me.write("mud.toml", created + GAME.replace("gui = true", 'gui = true\nicon = "art/comet.icns"') + libraries)
    me.run("mud build", code=2, has=["icon", "files"])
    me.write("mud.toml", created + GAME + libraries)
    me.run("mud run", has=[] if WINDOWS else [FIRST], lacks=["Fetching"])
    me.run("cat score.txt", has=[FIRST, "without a log"])
    me.run("mud run", has=["Running"], lacks=["Configuring", "Building"])
    me.run("mud run --bin comet", code=2, has=["Comet"])
    me.run("mud run --bin Comet", has=["Running"])

    # An icon.
    picture(me, "art/comet.icns", icns())
    me.write("mud.toml", created + GAME + '\n[bin.mac]\nfiles = ["art/comet.icns"]\n' + libraries)
    me.run("mud build", code=2, has=["macos"])
    me.write("mud.toml", created + GAME + '\n[bin.macos]\nfiles = ["art/comet.icn"]\n' + libraries)
    me.run("mud build", code=2, has=["art/comet.icn"])
    with_icon = created + GAME + '\n[bin.macos]\nfiles = ["art/comet.icns"]\n' + libraries
    me.write("mud.toml", with_icon)
    me.run("mud run", has=["Running"])
    if SYSTEM == "macos":
        me.run("plutil -p .mud/build/dev/bin/Comet.app/Contents/Info.plist", has=["comet.icns", '"Comet"', "0.1.0"])
    picture(me, "src/comet.ico", ico())
    me.write("src/comet.rc", '1 ICON "comet.ico"\n')
    me.run("mud run", has=["Running"])
    if WINDOWS and b"\x30\x90\xf0\xff" * 64 not in (me.cwd / ".mud/build/dev/bin/Comet.exe").read_bytes():
        me.problem("src/comet.rc", "the program has no icon")

    # Levels are edited, added and taken away.
    me.edit("assets/level1.txt", "..*...*..", "..*.*.*..")
    me.run("mud run", has=["Running"], lacks=["Linking"])
    me.run("cat score.txt", has=["First light: 3 comets"])
    me.write("assets/level2.txt", "Second light\n*\n")
    me.run("mud build")
    me.delete("assets/level2.txt")
    me.run("mud build")
    if any(name.endswith("level2.txt") for name in beside(me, ".mud/build/dev/bin")):
        me.problem("mud build", "the level that was deleted is still beside the program")
    me.rename("assets/level1.txt", "assets/level-1.txt")
    me.run("mud run", code=4)
    me.rename("assets/level-1.txt", "assets/level1.txt")
    me.edit("assets/level1.txt", "..*.*.*..", "..*...*..")
    me.run("mud run", has=["Running"])
    me.run("cat score.txt", has=[FIRST])

    # A test, which reads a level where it lies in the project.
    me.take("tests/level.cpp")
    me.run("mud test", has=["100% tests passed"])

    # A log while working, and a library of each system.
    me.run("mud add spdlog --profile dev", has=["Adding spdlog", "dev"])
    me.run("mud run", has=["Running"])
    me.run("cat score.txt", has=[FIRST, "with a log"], lacks=["without"])
    me.run("mud run --release", has=["Running"])
    me.run("cat score.txt", has=[FIRST, "without a log"])
    me.run("mud run", has=["Running"], lacks=["Building", "Configuring"])
    me.run("cat score.txt", has=["with a log"], lacks=["without"])
    both = manifest(me)[len(with_icon) - len(libraries):]
    me.write("mud.toml", created + GAME + LINKS.replace("[bin.macos]\n", '[bin.macos]\nfiles = ["art/comet.icns"]\n') + both)
    me.run("mud run", has=["Running"])
    me.run("mud status", has=["glfw", "spdlog"])

    # Given to a friend.
    me.run("mud install", code=2, has=["--prefix"])
    me.run("mud install --prefix dist", has=["Installing Comet.app" if SYSTEM == "macos" else "Installing bin/Comet"])
    me.run("mud status", has=["spdlog"])
    me.delete("score.txt")
    shutil.move(me.cwd / "dist", me.cwd.parent / "A friend's games")
    me.say("\n(moves dist to the folder `A friend's games`, and the project out of the way)")
    (me.cwd / ".mud").rename(me.cwd / ".mud-away")
    me.cd("..")
    start(me, game("A friend's games"), [FIRST, "without a log"])
    me.cd("comet")
    (me.cwd / ".mud-away").rename(me.cwd / ".mud")
    if SYSTEM == "macos":
        me.run('codesign -s - -f "../A friend\'s games/Comet.app"')

    # A second time into a folder that has the first: with a level less, and then without a window.
    me.write("assets/level2.txt", "Second light\n*\n")
    me.run("mud install --prefix dist", has=["Installing"])
    me.delete("assets/level2.txt")
    me.run("mud install --prefix dist", has=["Installing"])
    if any(name.endswith("level2.txt") for name in beside(me, "dist")):
        me.problem("mud install --prefix dist", "the level that was deleted is still given away")
    me.edit("mud.toml", "gui = true\n", "")
    me.run("mud run", has=[FIRST])
    me.run("mud install --prefix dist", has=["Installing bin/Comet"])
    beside(me, "dist")
    me.edit("mud.toml", 'main = "src/main.cpp"\n', 'main = "src/main.cpp"\ngui = true\n')
    me.run("mud run", has=["Running"])

    # The folder is moved to one with a space, and .mud is thrown away.
    me.cd("..")
    (me.cwd / "My Games").mkdir()
    me.rename("comet", "My Games/comet")
    me.cd("My Games/comet")
    me.run("mud run", has=["Running"])
    me.run("cat score.txt", has=[FIRST])
    shutil.rmtree(me.cwd / ".mud")
    me.say("\n(deletes .mud)")
    me.run("mud run", has=["Running"], lacks=["Fetching"])
    me.run("mud run", has=["Running"], lacks=["Configuring", "Building"])
    me.ends_the_day(["glfw", "spdlog"])
