"""A CMake project that leaves its CMake files behind, a step at a time, and is looked at before and after each."""

FILES = ("CMakeLists.txt", "version.h.in", "data/planets.txt", "data/embed.cmake", "lib/CMakeLists.txt",
         "lib/include/almanac/sky.hpp", "lib/orbit.cpp", "lib/crc.c", "lib/clock_windows.cpp",
         "lib/clock_posix.cpp", "app/main.cpp", "tests/sky.cpp")
SAYS = ["almanac 1.3, zlib 1, clock runs", "Earth: 150 million km, 1.00 years"]
# The command of the old CMakeLists.txt, as the page says to write it again.
PLANETS = """
add_custom_command(
  OUTPUT ${CMAKE_BINARY_DIR}/planets.inc
  COMMAND ${CMAKE_COMMAND} -DFROM=${MUD_PROJECT_DIR}/data/planets.txt
          -DTO=${CMAKE_BINARY_DIR}/planets.inc -P ${MUD_PROJECT_DIR}/data/embed.cmake
  DEPENDS ${MUD_PROJECT_DIR}/data/planets.txt ${MUD_PROJECT_DIR}/data/embed.cmake)
target_sources(bin_almanac PRIVATE ${CMAKE_BINARY_DIR}/planets.inc)
target_include_directories(bin_almanac PRIVATE ${CMAKE_BINARY_DIR})
install(FILES ${MUD_PROJECT_DIR}/data/planets.txt DESTINATION share/almanac)
"""


def shows(me, *names):
    for name in names:
        path = me.cwd / name
        me.say(f"\n(reads {name})\n{path.read_text(encoding='utf-8') if path.is_file() else 'it is not there'}")


def play(me):
    (me.cwd / "almanac").mkdir()
    me.cd("almanac")
    me.take(*FILES)
    me.run("git init -q -b main")
    me.run("mud add zlib", has=["Creating mud.toml", "Adding zlib"])
    me.run("mud run --bin almanac", has=SAYS)
    me.run("mud test", has=["100% tests passed"])
    me.run("mud compare", code=range(1, 3), has=["mud init --pure"])

    me.run("mud init --pure", has=["Creating mud.pure.toml", "Creating build.pure.cmake", "mud compare"])
    shows(me, "mud.pure.toml", "build.pure.cmake")
    me.run("git status --short", has=["mud.pure.toml"])
    me.run("mud run --bin almanac", has=SAYS)  # the CMake files still build
    me.run("mud compare", code=range(0, 2), has=["in the dev build"])
    me.run("mud build --pure", code=range(0, 2))
    me.run("mud init --pure", code=range(0, 3))  # once more, by mistake

    # What it left to be done.
    kept = (me.cwd / "build.pure.cmake").read_text(encoding="utf-8")
    me.write("build.pure.cmake", kept + PLANETS)
    me.run("mud compare", has=["No difference in the dev build"])
    me.run("mud compare --release", has=["No difference in the release build"])
    me.run("mud build --pure", has=["Finished dev"])
    me.run("mud run --pure --bin almanac", code=range(0, 3))
    me.run("mud run --pure", has=SAYS)
    me.run("mud test --pure", has=["100% tests passed"])
    me.run("mud run --pure --release", has=SAYS)
    me.run("mud run --bin almanac", has=SAYS)

    # A difference that compiles, and is a wrong program.
    whole = (me.cwd / "mud.pure.toml").read_text(encoding="utf-8")
    me.write("mud.pure.toml", whole.replace('"ALMANAC_METRIC"', ""))
    me.run("mud run --pure", has=["million miles"])
    me.run("mud compare", code=range(0, 2), has=["ALMANAC_METRIC", "1 difference in the dev build"])
    me.write("mud.pure.toml", whole)
    me.run("mud compare", has=["No difference"])

    # Work goes on in the CMake files meanwhile.
    me.write("lib/moon.cpp", "#include <almanac/sky.hpp>\n\nint moons() { return 1; }\n")
    me.edit("lib/CMakeLists.txt", "orbit.cpp crc.c", "orbit.cpp moon.cpp crc.c")
    me.edit("lib/CMakeLists.txt", "PRIVATE SKY_BUILDING", "PRIVATE SKY_BUILDING SKY_MOONS=1")
    me.run("mud compare", code=range(0, 2), has=["SKY_MOONS"])
    shows(me, "mud.pure.toml")
    me.edit("lib/CMakeLists.txt", " SKY_MOONS=1", "")
    me.run("mud compare", code=range(0, 2))
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud compare", code=range(0, 2))
    me.run("mud remove fmt", has=["Removing fmt"])
    me.run("mud status", has=["zlib"])

    # The last step of the page.
    if "moon.cpp" not in whole and "lib/*.cpp" not in whole:
        me.say("\n(mud.pure.toml lists its sources, so moon.cpp is taken out again)")
        me.edit("lib/CMakeLists.txt", "orbit.cpp moon.cpp crc.c", "orbit.cpp crc.c")
        me.delete("lib/moon.cpp")
    (me.cwd / "mud.pure.toml").replace(me.cwd / "mud.toml")
    (me.cwd / "build.pure.cmake").replace(me.cwd / "build.cmake")
    me.say("\n(mud.pure.toml becomes mud.toml, and build.pure.cmake becomes build.cmake)")
    me.delete("CMakeLists.txt")
    me.delete("lib/CMakeLists.txt")
    me.run("mud build", has=["Finished dev"])
    me.run("mud run", has=SAYS)
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run --release", has=SAYS)
    me.run("mud compare", code=range(1, 3))
    me.run("mud build --pure", code=range(1, 3))
    me.run("mud install --prefix dist", has=["Installing bin/almanac", "share/almanac"])
    me.run(me.typed("dist/bin/almanac"), has=SAYS)
    me.ends_the_day(["zlib"])

    # Where there is nothing to leave.
    me.cd("..")
    me.run("mud new fresh")
    me.cd("fresh")
    me.run("mud init --pure", code=range(1, 3), has=["CMakeLists.txt"])
