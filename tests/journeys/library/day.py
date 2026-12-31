"""A library of one's own with a public header, used by a second project through its folder and through git."""

from person import git

FORMATTED = """
std::string describe(const std::vector<Point>& outline) {
  return fmt::format("{:.1f} m2 inside {:.1f} m", area(outline), around(outline));
}

}  // namespace geometry
"""


def play(me):
    me.run("mud new geometry --lib", has=["Creating library `geometry`"])
    me.cd("geometry")
    me.run("mud test", has=["100% tests passed"])
    # The files that `mud new` made show the way; these take their place.
    for made in [*me.cwd.rglob("*.cpp"), *me.cwd.rglob("*.hpp")]:
        if ".mud" not in made.parts:
            me.delete(made.relative_to(me.cwd).as_posix())
    me.take("include/geometry/shapes.hpp", "src/shapes.cpp", "tests/shapes.cpp", version="geometry")
    me.run("mud build", has=["Finished dev"])
    me.run("mud test", has=["100% tests passed"])
    me.run("git init -b main")
    git(me.cwd, "config", "user.name", "Ada")
    git(me.cwd, "config", "user.email", "ada@example.com")
    me.run("git add .")
    me.run('git commit -q -m "Areas and outlines"')
    me.run("git tag v0.1.0")
    me.run("git status --short", lacks=[".mud", "compile_commands"])

    me.cd("..")
    me.run("mud new planner")
    me.cd("planner")
    me.run("mud add geometry --path ../geometry", has=["Adding geometry"])
    me.take("src/rooms.hpp", "src/rooms.cpp", "src/main.cpp", version="planner")
    me.write("flat.txt", "kitchen 0,0 4,0 4,3 0,3\nhall 0,0 1,0 1,5 0,5\n")
    me.run("mud run", has=["kitchen: 12 m2, 14 m of wall", "together: 17 m2"])
    me.run("mud add catch2 --dev", has=["Adding catch2"])
    me.take("tests/rooms.cpp", version="planner")
    me.run("mud test", has=["100% tests passed"])

    # The library is worked on beside the program: an edit there arrives here.
    me.cd("../geometry")
    me.run("mud add fmt", has=["Adding fmt"])
    me.edit("include/geometry/shapes.hpp", "#include <vector>", "#include <string>\n#include <vector>")
    me.edit("include/geometry/shapes.hpp", "double around(const std::vector<Point>& outline);",
            "double around(const std::vector<Point>& outline);\nstd::string describe(const std::vector<Point>& outline);")
    me.edit("src/shapes.cpp", "#include <cmath>", "#include <cmath>\n\n#include <fmt/format.h>")
    me.edit("src/shapes.cpp", "\n}  // namespace geometry\n", FORMATTED)
    me.run("mud test", has=["100% tests passed"])
    me.cd("../planner")
    me.edit("src/main.cpp", 'area << " m2, " << geometry::around(room.outline) << " m of wall\\n"',
            'geometry::describe(room.outline) << "\\n"')
    me.run("mud run", has=["kitchen: 12.0 m2 inside 14.0 m"])
    me.run("mud tree", has=["geometry", "fmt"])

    # Then it is published, and used from there.
    me.cd("../geometry")
    me.run("git add .")
    me.run('git commit -q -m "Describe an outline"')
    me.run("git tag v0.2.0")
    git(me.cwd.parent, "clone", "-q", "--bare", "geometry", "geometry.git")
    url = (me.cwd.parent / "geometry.git").as_uri()
    me.cd("../planner")
    me.run("mud remove geometry", has=["Removing geometry"])
    me.run(f"mud add geometry --git {url} --tag v0.2.0", has=["Adding geometry v0.2.0"])
    me.run("mud run", has=["kitchen: 12.0 m2 inside 14.0 m", "isolated"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud build --release", has=["Finished release"])
    me.run(me.program("planner", "release"), has=["together: 17 m2"])

    # A newer version of it, and then its newest state.
    me.cd("../geometry")
    me.edit("src/shapes.cpp", "m2 inside", "square metres inside")
    me.run('git commit -q -a -m "Say square metres"')
    me.run("git tag v0.3.0")
    me.run(f"git push -q {url} main v0.3.0")
    me.cd("../planner")
    me.run("mud update", has=["up to date"])
    me.edit("mud.toml", "v0.2.0", "v0.3.0")
    me.run("mud run", has=["kitchen: 12.0 square metres inside 14.0 m"])
    me.edit("mud.toml", 'tag = "v0.3.0"', 'branch = "main"')
    me.run("mud build", has=["Finished dev"])
    me.cd("../geometry")
    me.edit("src/shapes.cpp", "square metres", "sq. metres")
    me.run('git commit -q -a -m "Shorter"')
    me.run(f"git push -q {url} main")
    me.cd("../planner")
    me.run("mud run", has=["square metres"])
    me.run("mud update geometry", has=["Updating geometry"])
    me.run("mud run", has=["kitchen: 12.0 sq. metres inside 14.0 m"])

    me.rename("src/rooms.cpp", "src/reading.cpp")
    me.run("mud build", has=["Configuring", "Finished dev"])
    me.take("src/bin/largest-room.cpp", version="planner")
    me.run("mud run --bin largest-room", has=["the largest is the kitchen"])
    me.breaks("src/reading.cpp", "return rooms;", "return room;", ["room"])
    me.ends_the_day(["geometry", "catch2"], brought=["fmt"])
