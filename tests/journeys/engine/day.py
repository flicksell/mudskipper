"""The first week of a game engine in one repository: libraries, tools, an editor and a game, each with its own
mud.toml, grown from nothing. Its second week, with Vulkan, is `renderer`."""

import json
import shutil

from person import SYSTEM, WINDOWS, git

CORE, RENDER, GAME = "engine/core/", "engine/render/", "game/"
SYSTEM_NAME = {"windows": "on Windows, says user32", "linux": "on Linux, says uname",
               "macos": "on macOS, says Foundation"}[SYSTEM]
OTHER = {"windows": "linux", "linux": "macos", "macos": "windows"}[SYSTEM]
PLATFORM = """
[lib.windows]
sources = ["src/*_win32.cpp"]
links = ["user32"]

[lib.linux]
sources = ["src/*_linux.cpp"]

[lib.macos]
links = ["-framework Foundation"]
"""
EDITOR = """
[[bin]]
name = "editor"
main = "src/main.cpp"
gui = true
files = ["assets"]
"""
SUMS = """
[[test]]
name = "vec"
main = "tests/vec.cpp"

[[test]]
name = "sums-few"
main = "tests/sums.cpp"
args = ["few.txt", "6"]
folder = "tests/data"

[[test]]
name = "sums-many"
main = "tests/sums.cpp"
args = ["tests/data/many.txt", "55"]
"""
NOISE = """
[dependencies.noise]
path = "../../third/noise"
build = "sources"

[dependencies.noise.sources]
files = ["noise.c"]
headers = ["noise.h"]
"""


def manifest(me, member):
    return (me.cwd / member / "mud.toml").read_text(encoding="utf-8")


def adds(me, member, text):
    me.write(f"{member}/mud.toml", manifest(me, member) + text)


def empties(me, member):
    """Takes out the files that `mud new` made to show the way."""
    for made in sorted((me.cwd / member).rglob("*.?pp")):
        me.delete(made.relative_to(me.cwd).as_posix())


def removes(me, *folders):
    for folder in folders:
        shutil.rmtree(me.cwd / folder)
        me.say(f"\n(deletes {folder})")


def reports(me, line, *has):
    """Starts the editor with `line`, which writes into report.txt what it has to say, and reads that."""
    (me.cwd / "report.txt").unlink(missing_ok=True)
    me.run(line)
    me.run("cat report.txt", has=has)
    (me.cwd / "report.txt").unlink(missing_ok=True)


def clangd_finds(me, *files):
    """Each source has its line in the one compile_commands.json, with the folders of the members it uses."""
    path = me.cwd / "compile_commands.json"
    lines = {entry["file"].replace("\\", "/"): entry.get("command") or " ".join(entry["arguments"])
             for entry in json.loads(path.read_text(encoding="utf-8"))}
    me.say(f"\n(looks for {', '.join(name for name, _ in files)} in {path.name}, which has {len(lines)} files)")
    for name, folder in files:
        command = next((text for file, text in lines.items() if file.endswith("/" + name)), None)
        if command is None:
            me.problem(path.name, f"has no {name}")
        elif folder not in command.replace("\\\\", "/").replace("\\", "/"):
            me.problem(path.name, f"does not give {name} the folder {folder}")


def begins(me):
    """Members one by one, as the page on workspaces says."""
    me.run("mkdir mill")
    me.cd("mill")
    me.run("git init -q -b main")
    git(me.cwd, "config", "user.name", "Ada")
    git(me.cwd, "config", "user.email", "ada@example.com")
    me.write(".gitignore", ".mud/\ncompile_commands.json\n")
    me.write("mud.toml", '[workspace]\nmembers = ["engine/*", "game"]\n')
    me.run("mud build", code=2, has=["members", "mud new"])  # before there is any
    me.run("mud new engine/core --lib", code=2, has=["engine/core", "mud new core"])  # a path for a name
    me.run("mkdir engine")
    me.cd("engine")
    me.run("mud new core --lib", has=["Creating library `core`"])
    me.run("mud new render --lib", has=["Creating library `render`"])
    me.cd("..")
    me.run("mud new game", has=["Creating application `game`"])
    if me.run("mud build", has=["Finished dev"]).code != 0:  # two libraries, each with the test that mud wrote
        me.rename(CORE + "tests/add.cpp", CORE + "tests/core.cpp")
        me.run("mud build", has=["Finished dev"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run", code=2, has=["-p <member>", "core, game, render"])
    me.run("mud run -p game", has=["Hello from game!"])
    me.run("mud run -p gmae", code=2, has=["did you mean `game`"])
    me.run("mud run -p core", code=2, has=["`core` has no executable"])

    empties(me, "engine/core")
    empties(me, "engine/render")
    me.take(CORE + "include/core/log.hpp", CORE + "include/core/vec.hpp", CORE + "src/log.cpp", CORE + "src/vec.cpp",
            CORE + "src/names.h", CORE + "src/version.h.in", CORE + "tests/vec.cpp", RENDER + "include/render/image.hpp",
            RENDER + "src/image.cpp", RENDER + "src/names.h", RENDER + "tests/image.cpp", GAME + "src/main.cpp")
    # Nobody has said yet that one uses the other.
    me.run("mud build", code=1, has=["core/vec.hpp", "belongs to `core`", "mud add core -p render"])
    me.run("mud add core", code=2, has=["-p <member>"])
    me.run("mud add core -p render", has=["Adding core (../core)"])
    me.run("mud build", code=1, has=["belongs to `", "-p game"])
    me.run("mud add core render -p game", has=["Adding core", "Adding render"])
    me.run("mud run -p game", has=["[core] starts", "render drew 16x16"])  # each has a names.h of its own
    me.run("mud test", has=["100% tests passed", "out of 2"])
    me.run("mud add render -p core", code=2, has=["core -> render -> core"])
    me.run("git add .")
    me.run("git status --short", lacks=[" .mud/", "compile_commands"])
    me.run('git commit -q -m "An engine that draws a ball"')


def grows(me):
    """A library of each system's own, an editor with its files, and a member in a folder that nobody listed."""
    me.cd("engine")
    me.run("mud new platform --lib", has=["Creating library `platform`"], lacks=["members"])
    me.cd("..")
    empties(me, "engine/platform")
    me.take("engine/platform/include/platform/platform.hpp", "engine/platform/src/name_win32.cpp",
            "engine/platform/src/name_linux.cpp", "engine/platform/src/name_mac.mm")
    adds(me, "engine/platform", PLATFORM)
    me.run("mud build -p platform", has=["Finished dev"])

    # The folder is not in `members`.
    me.run("mud new editor", has=["Creating application `editor`", "members"])
    me.run("mud run -p editor", code=2, has=["`editor`", "members", 'add "editor"'])
    me.edit("mud.toml", '"game"', '"game", "editor"')
    me.run("mud run -p editor", has=["Hello from editor!"])
    me.take("editor/src/main.cpp", "editor/assets/theme.txt")
    adds(me, "editor", EDITOR)
    me.run("mud add core render platform -p editor", has=["Adding core", "Adding render", "Adding platform"])
    reports(me, "mud run -p editor -- report.txt", SYSTEM_NAME, "engine 0.1.0 at ", "dark theme", "render drew 32x32")
    me.write("editor/assets/theme.txt", "light\n")
    reports(me, "mud run -p editor -- report.txt", "light theme")
    me.cd("editor/src")
    me.run("mud build", has=["Finished dev"], lacks=["Configuring", "Building"])
    me.cd("../..")
    me.run("mud status", has=["core", "this workspace: engine/core"])
    me.run("mud tree", has=["editor v0.1.0", "core v0.1.0 (member)"])
    clangd_finds(me, ("game/src/main.cpp", "engine/render/include"), ("editor/src/main.cpp", "engine/platform/include"),
                 ("engine/core/tests/vec.cpp", "engine/core/include"))
    me.run("git add .")
    me.run('git commit -q -m "An editor, and what each system says"')


def tests(me):
    """Tests with arguments and files, and a header that the tests of two members share."""
    (me.cwd / "engine" / "testing").mkdir()
    me.cd("engine/testing")
    me.run("mud init --lib", has=["Creating library `testing`"])
    me.cd("../..")
    empties(me, "engine/testing")
    me.take("engine/testing/include/testing/near.hpp")  # all there is of it
    me.run("mud add core -p testing", has=["Adding core"])
    me.run("mud add testing --dev -p core", has=["Adding testing (../testing) to dev-dependencies"])
    me.run("mud add testing --dev -p render", has=["Adding testing"])
    me.edit(CORE + "tests/vec.cpp", "#include <core/vec.hpp>", "#include <core/vec.hpp>\n#include <testing/near.hpp>")
    me.edit(CORE + "tests/vec.cpp", "== 9.0f ? 0", "== 9.0f && near(sum, {2, 3, 4}) ? 0")
    me.run("mud test", has=["100% tests passed"])

    me.take(CORE + "tests/sums.cpp")
    me.write(CORE + "tests/data/few.txt", "1 2 3\n")
    me.write(CORE + "tests/data/many.txt", "1 2 3 4 5 6 7 8 9 10\n")
    adds(me, "engine/core", SUMS)
    me.run("mud test -p core", has=["sums-few", "sums-many", "100% tests passed", "out of 3"])
    me.run("mud test sums-few -p core", has=["100% tests passed", "out of 1"])
    me.cd("engine/core")
    me.run("mud test", has=["out of 3"])
    me.cd("../..")
    # Each member has a test called `vec`, which nothing says against until now.
    me.write(RENDER + "tests/vec.cpp", "int main() {}\n")
    me.run("mud test", code=2, has=["`core` and `render`", "test `vec`", "rename one"])
    me.rename(RENDER + "tests/vec.cpp", RENDER + "tests/render_vec.cpp")
    me.run("mud test", has=["100% tests passed", "out of 5"])


def tool(me):
    """A program of the workspace that another member's build runs."""
    (me.cwd / "tools").mkdir()
    me.cd("tools")
    me.run("mud new packer")
    me.cd("..")
    me.edit("mud.toml", '"game", "editor"', '"game", "editor", "tools/*"')
    me.take("tools/packer/src/main.cpp", "game/levels/one.txt")
    me.take("game/src/main.cpp", "game/build.cmake", version="later")
    if me.run("mud add packer -p game", code=2, has=["`packer`", "without a library", "bin_packer"]).code == 0:
        me.run("mud build", code=2, has=["`packer`", "without a library"])
        me.run("mud remove packer -p game", has=["Removing packer"])
    me.run("mud run -p game", has=["in a cave", "render drew 16x16"], lacks=["test_"])
    me.write("game/levels/one.txt", "a ship\n")
    me.run("mud run -p game", has=["in a ship"], lacks=["Configuring"])
    me.run("git add .")
    me.run('git commit -q -m "Levels"')


def switches(me):
    """What CMake can do for one member, and must not do to the others."""
    adds(me, "engine/render", "\n[cmake]\noptions = { RENDER_SHADOWS = true }\n")
    me.write(RENDER + "build.cmake", "if(RENDER_SHADOWS)\n  target_compile_definitions(render PUBLIC RENDER_SHADOWS)\nendif()\n")
    me.run("mud run -p game", has=["with shadows"])
    me.edit(RENDER + "mud.toml", "RENDER_SHADOWS = true", "RENDER_SHADOWS = false")
    me.run("mud run -p game", has=["render drew"], lacks=["with shadows"])
    me.write(RENDER + "build.cmake", "target_precompile_headers(render PRIVATE <algorithm> <string> <vector>)\n")
    me.run("mud build", has=["Finished dev"])
    me.delete(RENDER + "build.cmake")
    # Files compiled as one, in `render`: those of `core` cannot be.
    me.edit(RENDER + "mud.toml", "RENDER_SHADOWS = false", "CMAKE_UNITY_BUILD = true")
    me.run("mud build", has=["Finished dev"])
    me.run("mud run -p game", has=["render drew"])
    # Flags for CMake are for the whole workspace, and for one member there is a key.
    me.edit(RENDER + "mud.toml", "CMAKE_UNITY_BUILD = true",
            'CMAKE_CXX_FLAGS = "' + ("/EHsc " if WINDOWS else "") + '-DONLY_IN_RENDER"')
    me.run("mud build", has=["Finished dev", "`render`", "CMAKE_CXX_FLAGS", "every member", "[build]"])
    me.run("git checkout -q " + RENDER + "mud.toml")
    adds(me, "engine/render", '\n[build]\nflags = ["-DONLY_IN_RENDER"]\n')
    me.write(GAME + "src/switch.cpp", "#ifdef ONLY_IN_RENDER\n#error a flag of another member\n#endif\n")
    me.run("mud build", has=["Finished dev"])
    me.delete(GAME + "src/switch.cpp")
    me.run("git checkout -q .")


def libraries(me):
    """A library of the index in two members, and one that is a folder of CMake files."""
    me.run("mud add fmt -p core", has=["Adding fmt"])
    adds(me, "editor", '\n[dependencies.fmt]\nversion = "12"\noptions = { FMT_OS = false }\n')
    me.run("mud build", code=2, has=["`core` and `editor` ask for `fmt` in different ways", "[overrides]"])
    me.write("mud.toml", manifest(me, ".") + '\n[overrides]\nfmt = { version = "12.2.1", options = { FMT_OS = false } }\n')
    me.run("mud build", has=["Finished dev"])
    me.run("mud tree --why fmt", has=["core v0.1.0 -> fmt"])
    me.run("git checkout -q .")
    me.run("git clean -fdq")

    me.take("third/noise/CMakeLists.txt", "third/noise/noise.h", "third/noise/noise.c")
    me.edit("mud.toml", '"tools/*"', '"tools/*", "third/*"')
    me.run("mud build", code=2, has=["third/", "CMakeLists.txt", "--path"])  # it is no member
    me.edit("mud.toml", ', "third/*"', "")
    me.run("mud add noise --path third/noise -p render", has=["Adding noise"])
    me.run("mud build", code=1, has=["`noise` installs nothing"])
    me.run("mud remove noise -p render", has=["Removing noise"])
    adds(me, "engine/render", NOISE)
    me.edit(RENDER + "src/image.cpp", "#include <core/log.hpp>\n", "#include <core/log.hpp>\n#include <noise.h>\n")
    me.edit(RENDER + "src/image.cpp", '" lit"', '" lit" + (noise(1) >= 0 ? ", noisy" : "")')
    me.run("mud run -p game", has=["lit, noisy"])
    me.run("git add .")
    me.run('git commit -q -m "Noise"')


def moves(me):
    """Members that come, go, move and get another name, also by changing the branch."""
    me.run("git checkout -q -b audio")
    me.cd("engine")
    me.run("mud new audio --lib")
    me.cd("..")
    empties(me, "engine/audio")
    me.take("engine/audio/include/audio/tone.hpp", "engine/audio/src/tone.cpp")
    me.run("mud add audio -p game", has=["Adding audio"])
    me.edit("game/src/main.cpp", "#include <core/log.hpp>", "#include <audio/tone.hpp>\n#include <core/log.hpp>")
    me.edit("game/src/main.cpp", 'core::log("starts");', 'core::log(audio::tone(0) == 0.0f ? "sings" : "growls");')
    me.run("mud run -p game", has=["[core] sings"])
    me.run("git add .")
    me.run('git commit -q -m "A tone"')
    me.run("git checkout -q main")
    me.run("mud run -p game", has=["[core] starts"])
    me.run("mud build", has=["Finished dev"])
    me.run("git checkout -q audio")
    me.run("mud run -p game", has=["[core] sings"])
    me.run("git checkout -q main")

    # platform becomes system: the folder first, then the name, then who uses it.
    me.rename("engine/platform", "engine/system")
    me.run("mud build", code=2, has=["`platform`", "../engine/system"])
    me.edit("engine/system/mud.toml", 'name = "platform"', 'name = "system"')
    me.run("mud build", code=range(1, 3), has=["`platform`", "engine/system"])  # and how it is called now
    me.edit("editor/mud.toml", 'platform = { path = "../engine/platform" }', 'system = { path = "../engine/system" }')
    reports(me, "mud run -p editor -- report.txt", SYSTEM_NAME)
    # The game goes into a folder of its own.
    (me.cwd / "apps").mkdir()
    me.rename("game", "apps/game")
    me.run("mud build", code=2, has=["`game`", "workspace.members"])
    me.edit("mud.toml", '"game"', '"apps/*"')
    me.run("mud build", code=2, has=["apps/game/mud.toml", "../../engine/core"])
    me.write("apps/game/mud.toml", manifest(me, "apps/game").replace('"../engine', '"../../engine'))
    me.run("mud run -p game", has=["[core] starts", "in a ship"])
    me.run("git add .")
    me.run('git commit -q -m "Other names"')

    # A member for one system, whose files no other compiles.
    me.cd("engine")
    me.run("mud new overlay --lib")
    me.cd("..")
    empties(me, "engine/overlay")
    me.write("engine/overlay/src/overlay.cpp", "#error not for this system\n")
    adds(me, "engine/overlay", f'\n[lib.{OTHER}]\nsources = ["src/**/*.cpp"]\n')
    me.run("mud add overlay -p editor")
    me.run("mud build", has=["Finished dev"])
    me.run("git checkout -q .")
    removes(me, "engine/overlay")

    # Another copy of it all beside this one.
    me.cd("..")
    me.run("git clone -q mill mill-two")
    me.cd("mill-two")
    me.run("mud build", has=["Finished dev"], lacks=["Fetching"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run -p game", has=["in a ship"])
    me.cd("../mill")
    me.run("mud build", has=["Finished dev"])


def ships(me):
    """The release build, and the editor with its files for somebody else."""
    me.run("mud build --release", has=["Configuring workspace (release)", "Finished release"])
    me.run("mud run -p game --release", has=["in a ship"])
    me.run("mud install --prefix dist -p editor", has=["Installing `editor`"], lacks=["game", "packer", "lib/"])
    if SYSTEM == "macos":
        reports(me, "dist/editor.app/Contents/MacOS/editor report.txt", "light theme", SYSTEM_NAME)
    elif WINDOWS:  # PowerShell waits for no program with windows by itself
        reports(me, r"Start-Process -Wait .\dist\bin\editor.exe report.txt", "light theme", SYSTEM_NAME)
    else:
        reports(me, "dist/bin/editor report.txt", "light theme", SYSTEM_NAME)
    me.run("mud install --prefix all", has=["Installing bin/game", "Installing bin/packer", "include/core/"])
    removes(me, "dist", "all")
    me.cd("engine/core")
    me.run("mud update", has=["up to date"])
    me.run("mud clean", has=["Removing"])
    me.cd("../..")
    me.run("mud build", has=["Finished dev"], lacks=["Fetching"])
    me.breaks("engine/core/src/vec.cpp", "a.x + b.x", "a.x + c.x", ["c"])
    me.run("git status --short", lacks=[".mud", "compile_commands"])


def play(me):
    for part in (begins, grows, tests, tool, switches, libraries, moves, ships):
        me.say(f"\n(== {part.__doc__.splitlines()[0]})")
        part(me)
