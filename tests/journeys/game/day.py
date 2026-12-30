"""A 2D game: a window, a picture that is loaded, keys that are read. Played with SDL's dummy driver."""

import struct
import zlib

from person import SYSTEM

PACKAGES = "sudo apt-get install -y xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev"


def picture(width, height):
    """A PNG file with an orange fish's worth of pixels."""
    def part(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    rows = b"".join(b"\0" + b"\xf0\x90\x30\xff" * width for _ in range(height))
    return (b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + part(b"IDAT", zlib.compress(rows)) + part(b"IEND", b""))


def play(me):
    me.run("mud new catcher")
    me.cd("catcher")
    me.run("mud search sdl", has=["sdl3", "sdl3_image"])
    me.run("mud add sdl3 sdl3_image", has=["Adding sdl3 ", "Adding sdl3_image"])
    me.take("include/catcher/game.hpp", "src/game.cpp", "src/picture.cpp", "src/main.cpp")
    (me.cwd / "assets").mkdir()
    (me.cwd / "assets" / "fish.png").write_bytes(picture(32, 24))
    if SYSTEM == "linux":  # a machine on which nobody has built a program with a window yet
        me.run("mud build", code=1, has=["sudo apt", "xorg-dev", "libwayland-dev", "libxkbcommon-dev"])
        me.run(f"sudo apt-get update && {PACKAGES}")
    me.run("mud build", has=["Finished dev", "isolated"])
    me.say("\n(from here on SDL_VIDEO_DRIVER=dummy is set: there is no display)")
    me.env["SDL_VIDEO_DRIVER"] = "dummy"
    me.run("mud run -- 120", has=["dummy: a picture of 32x24"])
    me.run("mud run -- 120", has=["dummy: a picture"], lacks=["Building", "Configuring"])

    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.take("tests/game.cpp")
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add glm", has=["Adding glm"])
    me.take("src/game.cpp", version="later")
    me.run("mud test", has=["100% tests passed"])
    me.run("mud build --release", has=["Finished release"])
    me.run(f"{me.program('catcher', 'release')} 60", has=["dummy: a picture of 32x24"])
    me.run("mud update", has=["up to date"])
    me.run("mud remove glm", has=["Removing glm"])
    me.take("src/game.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/picture.cpp", "src/drawing.cpp")
    me.run("mud build", has=["drawing.cpp", "Finished dev"])
    me.take("src/bin/picture-size.cpp")
    me.run("mud run --bin picture-size", has=["32 x 24"])
    me.run("mud run --bin catcher -- 10", has=["dummy: a picture"])
    me.breaks("src/game.cpp", "game.hpp>", "gmae.hpp>", ["catcher/gmae.hpp"])
    me.ends_the_day(packages=["sdl3", "sdl3_image", "doctest"])
