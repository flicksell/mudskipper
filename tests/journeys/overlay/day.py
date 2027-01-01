"""A game with a profiler and an overlay for its developers, which the one that is given away has not."""

from person import SYSTEM, WINDOWS

OPTION = ('profiles = ["dev"] }', 'profiles = ["dev"], options = { TRACY_ENABLE = true } }')
if SYSTEM == "macos":  # what it says itself on a virtual Mac, whose processor has no steady clock
    OPTION = (OPTION[0], OPTION[1].replace("= true", "= true, TRACY_TIMER_FALLBACK = true"))
UNGUARDED = '#include <tracy/Tracy.hpp>\n'
WORKSHOP = """if(TARGET Tracy::TracyClient)
  target_compile_definitions(bin_rocks PRIVATE ROCKS_WORKSHOP)
endif()
"""
TOOLS = ("rocks overlay", "Dear ImGui", "TRACY_", "Tracy Profiler")


def play(me):
    me.run("mud new rocks")
    me.cd("rocks")
    me.take("include/rocks/world.hpp", "src/profiling.hpp", "src/world.cpp", "src/overlay.hpp", "src/overlay.cpp",
            "src/main.cpp", "tests/world.cpp")
    me.run("mud run", has=["60 frames, 5 rocks", "without an overlay", "without a profiler"])

    # The profiler and the overlay, as the page says.
    me.run("mud add tracy --profile dev", has=["Adding tracy ", "in the dev profile only"])
    me.run("mud run", has=["Building tracy", "without a profiler", "without an overlay", "isolated"])
    me.edit("mud.toml", *OPTION)  # Tracy is there, and records nothing until it is turned on
    me.run("mud run", has=["Building tracy", "with the profiler"])
    me.run("mud add imgui --profile dev", has=["Adding imgui ", "in the dev profile only"])
    me.run("mud run", has=["with the profiler", "with the overlay"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud build --release", has=["Skipping `tracy`", "Skipping `imgui`", "Finished release", "isolated"],
           lacks=["Building tracy", "Building imgui"])
    me.run(me.program("rocks", "release"), has=["60 frames", "without an overlay", "without a profiler"])
    me.holds(me.program("rocks"), has=TOOLS[:1])
    me.holds(me.program("rocks", "release"), lacks=TOOLS)
    me.run("mud run --release", has=["without an overlay"], lacks=["Configuring", "Building"])
    me.run("mud test --release", has=["100% tests passed"])
    me.run("mud status", has=["tracy", "imgui"])
    me.run("mud tree", has=["tracy", "imgui"])
    me.run("mud build", has=["Finished dev"], lacks=["Configuring", "Building"])
    me.run("mud status", has=["tracy", "imgui"])
    me.run("mud tree --why tracy", has=["rocks v0.1.0 -> tracy"])

    # Forgotten around one include.
    me.edit("src/world.cpp", '#include "profiling.hpp"\n', UNGUARDED)
    me.run("mud build", has=["Finished dev"])
    me.run("mud build --release", code=1, has=["Tracy.hpp", "belongs to `tracy`", "in the dev profile only", "__has_include"])
    me.edit("src/world.cpp", UNGUARDED, '#include "profiling.hpp"\n')
    me.run("mud build --release", has=["Finished release"])

    # What the page shows for build.cmake.
    me.write("build.cmake", WORKSHOP)
    me.run("mud run", has=["the workshop edition"])
    me.run("mud run --release", has=["without a profiler"], lacks=["the workshop edition"])

    # Slips.
    me.run("mud add fmt --profile debug", code=2, has=["debug", "dev", "release"])
    manifest = (me.cwd / "mud.toml").read_text(encoding="utf-8")
    me.write("mud.toml", manifest.replace('profiles = ["dev"]', 'profiles = "dev"', 1))
    me.run("mud build", code=2, has=["mud.toml:", "profiles", "array"])
    me.write("mud.toml", manifest.replace('profiles = ["dev"]', 'profile = ["dev"]', 1))
    me.run("mud build", code=2, has=["mud.toml:", "profiles"])
    me.write("mud.toml", manifest.replace('profiles = ["dev"]', 'profiles = ["Dev"]', 1))
    me.run("mud build", code=2, has=["mud.toml:", "dev"])
    me.write("mud.toml", manifest)

    # A library that is there already, and is wanted in dev builds only from now on.
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud add fmt --profile dev", code=2, has=["write `profiles"])
    version = next(line.split('"')[1] for line in (me.cwd / "mud.toml").read_text(encoding="utf-8").splitlines()
                   if line.startswith("fmt"))
    me.edit("mud.toml", f'fmt = "{version}"', f'fmt = {{ version = "{version}", profiles = ["dev"] }}')
    me.run("mud build --release", has=["Skipping `fmt`"])
    # And the other way round: the profiler in every build.
    me.run("mud add tracy", has=["Keeping tracy", "in the dev profile only", "remove `profiles`"])
    me.edit("mud.toml", 'profiles = ["dev"], options = { TRACY', 'options = { TRACY')
    me.run("mud run --release", has=["without an overlay", "with the profiler"])
    me.run("mud remove fmt tracy", has=["Removing fmt", "Removing tracy"])
    me.run("mud run", has=["with the overlay", "without a profiler"], lacks=["the workshop edition"])
    me.run("mud add tracy --profile dev", has=["Adding tracy"])
    manifest = (me.cwd / "mud.toml").read_text(encoding="utf-8")
    me.write("mud.toml", "\n".join(line.replace(*OPTION) if line.startswith("tracy") else line
                                   for line in manifest.split("\n")))
    me.run("mud run", has=["with the profiler"])

    # The game is given away, and a colleague gets one with the tools.
    me.run("mud install --prefix out/players", has=["Installing bin/rocks"])
    me.run("mud install --prefix out/team --profile dev", has=["Installing bin/rocks"])
    me.run(me.typed("out/players/bin/rocks"), has=["without an overlay", "without a profiler"])
    me.run(me.typed("out/team/bin/rocks"), has=["with the overlay", "with the profiler"])
    me.holds(me.typed("out/players/bin/rocks"), lacks=TOOLS)

    # The overlay as a shared library: the release program needs none beside it.
    me.edit("mud.toml", 'imgui = { version = "', 'imgui = { options = { BUILD_SHARED_LIBS = true' + (
        ", CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS = true" if WINDOWS else "") + ' }, version = "')
    me.run("mud run", code=range(0, 2), has=["with the overlay"])
    me.run("mud run --release", has=["without an overlay"])
    me.run("mud install --prefix out/players2", has=["Installing bin/rocks"], lacks=["imgui."])

    # A test of the overlay, which a release build cannot have.
    me.run("mud add doctest --dev --profile dev", has=["Adding doctest"])
    me.run("mud test", has=["100% tests passed"])
    me.ends_the_day(["tracy", "imgui"])
    me.run("mud build --release", has=["Finished release"], lacks=["Fetching", "Resolving"])

    # The simulation moves into a library of its own, which the game and a tool use.
    me.cd("..")
    (me.cwd / "studio").mkdir()
    me.cd("studio")
    me.write("mud.toml", '[workspace]\nmembers = ["sim", "viewer"]\n')
    me.run("mud new sim --lib")
    me.run("mud new viewer")
    me.write("sim/src/sim.cpp", '#include <sim/sim.hpp>\n\n#include "profiling.hpp"\n\n'
             "namespace sim {\nint add(int a, int b) {\n  ZoneScoped;\n  return a + b;\n}\n}  // namespace sim\n")
    me.write("sim/src/profiling.hpp", (me.files / "src/profiling.hpp").read_text(encoding="utf-8"))
    me.write("viewer/src/main.cpp", '#include <sim/sim.hpp>\n\n#include <cstdio>\n\nint main() {\n'
             '  std::printf("%d\\n", sim::add(2, 3));\n#ifdef TRACY_ENABLE\n  std::puts("profiled");\n'
             '#else\n  std::puts("plain");\n#endif\n}\n')
    me.run("mud add sim -p viewer", has=["Adding sim"])
    me.run("mud add tracy --profile dev -p sim", has=["Adding tracy", "in the dev profile only"])
    (me.cwd / "sim" / "mud.toml").write_text((me.cwd / "sim" / "mud.toml").read_text(encoding="utf-8")
                                             .replace(*OPTION), encoding="utf-8", newline="\n")
    me.say("\n(turns TRACY_ENABLE on in sim/mud.toml)")
    me.run("mud run -p viewer", has=["5", "profiled"])
    me.run("mud run -p viewer --release", has=["5", "plain", "Skipping `tracy`"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud tree", has=["tracy"])
    me.run("mud status", has=["tracy"])
    # The tool is for the developers: it has the profiler in every build, and so has all of it.
    me.run("mud add tracy -p viewer", code=2, has=["in different ways", "write the same entry in both"])
    entry = next(line for line in (me.cwd / "sim" / "mud.toml").read_text(encoding="utf-8").split("\n")
                 if line.startswith("tracy")).replace('profiles = ["dev"], ', "")
    me.write("viewer/mud.toml", (me.cwd / "viewer" / "mud.toml").read_text(encoding="utf-8").replace(
        "[dependencies]\n", f"[dependencies]\n{entry}\n"))
    me.run("mud run -p viewer --release", has=["5", "profiled"], lacks=["Skipping `tracy`"])
    me.run("mud test --release", has=["100% tests passed"])
