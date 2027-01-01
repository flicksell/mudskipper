"""A program with pictures and a shared library, put into a folder for people who have only that folder."""

import shutil

from person import SYSTEM, WINDOWS

ASSETS = 'install(DIRECTORY "${MUD_PROJECT_DIR}/assets" DESTINATION share/gallery)\n'
SHARED = 'fmt = { options = { BUILD_SHARED_LIBS = true }, version = "'
LIBRARY = {"windows": "fmt.dll", "linux": "libfmt.so", "macos": "libfmt."}[SYSTEM]
SHOWS = ["harbour: The harbour at seven", "mill: The mill in snow"]


def given_away(me, folder, *programs):
    """Runs what is in `folder` at another place, with the project's build and all of `mud` out of reach."""
    home = me.cwd.parent.parent.parent / "home"
    place = me.cwd.parent / "visitor" / "My Gallery"
    shutil.rmtree(place, ignore_errors=True)
    shutil.copytree(me.cwd / folder, place, symlinks=True)
    hidden = [(home, home.with_name("home-away"))] + [
        (path, path.with_name(path.name + "-away")) for path in (me.cwd / ".mud", me.cwd / folder)]
    for path, away in hidden:
        path.rename(away)
    me.say(f"\n(copies {folder} to {place}; the folders {', '.join(path.name for path, _ in hidden)} are renamed)")
    project = me.cwd
    me.cd(place)
    for name, has in programs:
        me.run(me.typed(f"bin/{name}"), has=has)
    me.cd(project)
    for path, away in hidden:
        away.rename(path)
    me.say("\n(and the folders get their names back)")


def play(me):
    me.run("mud new gallery")
    me.cd("gallery")
    me.take("src/main.cpp", "src/place.hpp", "src/place.cpp", "assets/harbour.txt", "assets/mill.txt")
    me.write("LICENSE", "Look, do not touch.\n")
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud run", has=SHOWS)
    me.run("mud install --prefix dist", has=["Installing bin/gallery", "share/licenses/"])
    me.run(me.typed("dist/bin/gallery"), has=SHOWS)

    # The pictures come along only when asked for.
    me.write("build.cmake", ASSETS)
    me.run("mud install --prefix dist", has=["Installing bin/gallery", "share/gallery"])
    given_away(me, "dist", ("gallery", SHOWS))

    # fmt as a shared library.
    me.edit("mud.toml", 'fmt = "', SHARED)
    text = (me.cwd / "mud.toml").read_text(encoding="utf-8")
    me.write("mud.toml", "\n".join(line + " }" if line.startswith("fmt =") else line for line in text.split("\n")))
    me.run("mud run", has=SHOWS)
    me.run(me.program("gallery"), has=SHOWS)
    me.run("mud install --prefix dist", has=["Installing bin/gallery", LIBRARY])
    given_away(me, "dist", ("gallery", SHOWS))
    me.run("mud install --prefix dist", has=["Installing bin/gallery", LIBRARY], lacks=["Building", "Configuring"])
    me.write("assets/orchard.txt", "The orchard, unfinished\n")
    me.run("mud install --prefix dist", has=["share/gallery"])
    given_away(me, "dist", ("gallery", [*SHOWS, "orchard: The orchard"]))
    me.run("mud install --prefix dist-dev --profile dev", has=["Finished dev", "Installing bin/gallery"])
    given_away(me, "dist-dev", ("gallery", SHOWS))

    # A second program, a test, and a name with a space.
    me.write("src/bin/count-pictures.cpp", "#include <cstdio>\n\nint main() { std::puts(\"3 pictures\"); }\n")
    me.write("tests/place.cpp", '#include "place.hpp"\n\nint main() { return program_folder().empty() ? 1 : 0; }\n')
    me.run("mud test", has=["100% tests passed"])
    me.run('mud install --prefix "for visitors"', has=["Installing bin/gallery", "Installing bin/count-pictures"],
           lacks=["test_place", "libgallery"])
    given_away(me, "for visitors", ("gallery", SHOWS), ("count-pictures", ["3 pictures"]))

    # Back to one file, into the same folder.
    me.run("mud remove fmt", has=["Removing fmt"])
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud install --prefix dist", has=["Installing bin/gallery"], lacks=[LIBRARY])
    me.say(f"\n(dist has: {sorted(path.relative_to(me.cwd / 'dist').as_posix() for path in (me.cwd / 'dist').rglob('*') if path.is_file())})")
    given_away(me, "dist", ("gallery", SHOWS))

    # A slip in the code: nothing is installed over the last good one.
    me.edit("src/main.cpp", "int main() {", "int main() {\n  oops")
    me.run("mud install --prefix dist", code=1, has=["main.cpp", "oops"], lacks=["Installing"])
    me.edit("src/main.cpp", "int main() {\n  oops", "int main() {")
    given_away(me, "dist", ("gallery", SHOWS))
    me.ends_the_day(["fmt"])

    # Two packages and a shared library between them.
    me.cd("..")
    (me.cwd / "museum").mkdir()
    me.cd("museum")
    me.write("mud.toml", '[workspace]\nmembers = ["frames", "hall", "shop"]\n')
    me.run("mud new frames --lib")
    me.run("mud new hall")
    me.run("mud new shop")
    me.write("frames/mud.toml", (me.cwd / "frames" / "mud.toml").read_text(encoding="utf-8") + '\n[lib]\ntype = "shared"\n')
    me.write("frames/build.cmake", "set_target_properties(frames PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)\n")
    for name in ("hall", "shop"):
        me.run(f"mud add frames -p {name}", has=["Adding frames"])
        me.write(f"{name}/src/main.cpp", "#include <frames/frames.hpp>\n\n#include <cstdio>\n\n"
                 f'int main() {{ std::printf("{name}: %d frames\\n", frames::add(2, 3)); }}\n')
    me.run("mud run -p hall", has=["hall: 5 frames"])
    me.run("mud install --prefix out-all", code=range(0, 3))
    me.run("mud install -p hall --prefix out", has=["Installing bin/hall", "frames"], lacks=["Installing bin/shop"])
    me.run("mud install -p shop --prefix out", has=["Installing bin/shop", "frames"])
    given_away(me, "out", ("hall", ["hall: 5 frames"]), ("shop", ["shop: 5 frames"]))
    if not WINDOWS:  # a link to it from a folder on PATH, as one does
        (me.cwd / "links").mkdir()
        me.run("ln -s ../out/bin/hall links/hall && links/hall", has=["hall: 5 frames"])
