"""The second week of a game engine: Vulkan, a window, shaders and a profiler in the libraries of one workspace, an
editor and a game on top. Nothing here needs a screen or a graphics card."""

import shutil

from person import SYSTEM, WINDOWS

PACKAGES = "sudo apt-get install -y xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev"
DRIVER = "devices" if SYSTEM == "macos" else "Vulkan: "  # the other machines have no driver, and say so
SOURCES = {
    "engine/core": ["include/core/frame.hpp", "src/frame.cpp"],
    "engine/platform": ["include/platform/window.hpp", "src/window.cpp", "tests/window.cpp"],
    "engine/render": ["include/render/gpu.hpp", "include/render/shaders.hpp", "src/gpu.cpp", "src/libraries.cpp",
                      "src/shaders.cpp", "shaders/ball.vert", "shaders/camera.glsl", "tests/gpu.cpp"],
}
EDITOR = """
[[bin]]
name = "editor"
main = "src/main.cpp"
gui = true
files = ["assets"]
"""
TRACY = "TRACY_ENABLE = true" + (", TRACY_TIMER_FALLBACK = true" if SYSTEM == "macos" else "")


def reports(me, line, *has):
    """Starts the editor with `line`, which writes into report.txt what it has to say, and reads that."""
    (me.cwd / "report.txt").unlink(missing_ok=True)
    me.run(line)
    me.run("cat report.txt", has=has)
    (me.cwd / "report.txt").unlink(missing_ok=True)


def compiles_again(me, shader, lacks=()):
    """Builds, and looks whether the shader's words were written anew."""
    words = me.cwd / ".mud/build/dev/member-render/shaders" / f"{shader}.h"
    before = words.stat().st_mtime_ns if words.exists() else 0
    me.run("mud build", has=["Finished dev"], lacks=["Configuring", *lacks])
    if not words.exists() or words.stat().st_mtime_ns == before:
        me.problem("mud build", f"did not compile {shader} again")


def manifest(me, member):
    return (me.cwd / member / "mud.toml").read_text(encoding="utf-8")


def play(me):
    me.run("mkdir forge")
    me.cd("forge")
    me.write("mud.toml", '[workspace]\nmembers = ["engine/*", "editor", "game"]\n')
    me.write(".gitignore", ".mud/\ncompile_commands.json\n")
    me.run("mkdir engine")
    me.cd("engine")
    for name in ("core", "platform", "render"):
        me.run(f"mud new {name} --lib", has=[f"Creating library `{name}`"])
    me.cd("..")
    me.run("mud new editor")
    me.run("mud new game")
    for member, files in SOURCES.items():
        for made in sorted((me.cwd / member).rglob("*.?pp")):
            me.delete(made.relative_to(me.cwd).as_posix())
        me.take(*(f"{member}/{name}" for name in files))
    me.take("editor/src/main.cpp", "editor/assets/scene.txt", "game/src/main.cpp")
    me.write("editor/mud.toml", manifest(me, "editor") + EDITOR)
    me.run("mud add core platform render -p editor", has=["Adding core", "Adding platform", "Adding render"])
    me.run("mud add core render -p game", has=["Adding core", "Adding render"])

    # The libraries, member by member.
    me.run("mud search vulkan", has=["vulkan-headers", "vulkan-memory-allocator", "volk", "moltenvk"])
    me.run("mud build -p platform", code=1, has=["GLFW/glfw3.h", "belongs to `glfw`", "mud add glfw -p platform"])
    me.run("mud add glfw -p platform", has=["Adding glfw"])
    if SYSTEM == "linux":  # a machine on which nobody has built a program with a window yet
        me.run("mud build -p platform", code=1, has=["sudo apt", "xorg-dev", "libwayland-dev"])
        me.run(f"sudo apt-get update -qq && {PACKAGES} -qq")
    me.run("mud test -p platform", has=["100% tests passed"])
    me.run("mud add volk vulkan-headers vulkan-memory-allocator vulkan-loader moltenvk glslang -p render",
           has=["Adding volk", "Adding vulkan-loader", "Adding moltenvk", "Adding glslang"])
    me.write("engine/render/mud.toml", manifest(me, "engine/render").replace(
        "\nmoltenvk = \"1.4.2\"", "\nmoltenvk = { version = \"1.4.2\", options = { BUILD_SHARED_LIBS = true } }"))
    me.run("mud build -p render", code=1, has=["shaders/ball.vert.h"])  # nobody compiles the shader yet
    build = "".join((me.files / "engine/render" / name).read_text(encoding="utf-8")
                    for name in ("build.cmake", "driver.cmake"))
    me.write("engine/render/build.cmake", build)
    if SYSTEM == "macos":
        me.say("\n(from here on MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0 is set: this Mac is a virtual one)")
        me.env["MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS"] = "0"
    me.run("mud test -p render", has=["100% tests passed"])
    me.run("mud run -p game", has=["Vulkan: ", DRIVER, "watched by nobody"])
    reports(me, "mud run -p editor -- report.txt", "640 wide", DRIVER, "memory: placed", "shader: compiled",
            "a ball on a table", "watched by nobody")
    me.run("mud status", has=["volk", "glfw", "glslang", "this workspace: engine/render"])
    me.run("mud tree --why vulkan-headers", has=["render v0.1.0 -> ", "editor v0.1.0 -> render v0.1.0 (member)"])

    # Shaders are worked on.
    me.edit("engine/render/shaders/camera.glsl", "mat4 view;", "mat4 view; vec4 eye;")
    me.edit("engine/render/shaders/ball.vert", "vec4(position, 1.0)", "vec4(position, 1.0) + camera.eye")
    compiles_again(me, "ball.vert")
    me.edit("engine/render/shaders/camera.glsl", "vec4 eye;", "vec4 eye; float zoom;")
    compiles_again(me, "ball.vert")  # for the file that it includes
    me.edit("engine/render/shaders/ball.vert", "camera.eye", "camera.eyes")
    me.run("mud build", code=1, has=["ball.vert", "eyes"])
    me.edit("engine/render/shaders/ball.vert", "camera.eyes", "camera.eye")
    me.write("engine/render/shaders/ball.frag", "#version 450\nlayout(location = 0) out vec4 colour;\n"
             "void main() { colour = vec4(1.0); }\n")
    compiles_again(me, "ball.frag", lacks=["GLOB"])

    # A profiler in two members, for its developers only.
    me.run("mud add tracy --profile dev -p core", has=["Adding tracy", "in the dev profile only"])
    me.edit("engine/core/mud.toml", 'profiles = ["dev"] }', 'profiles = ["dev"], options = { ' + TRACY + " } }")
    me.run("mud add tracy --profile dev -p game", has=["Adding tracy", "with the settings that `core` has"])
    me.run("mud run -p game", has=["watched by the profiler"])
    me.run("mud build --release", has=["Skipping `tracy`", "Finished release"], lacks=["Building tracy"])
    me.run("mud run -p game --release", has=["watched by nobody"])
    # The validation layer, whose first build takes long: a release build is to do without.
    me.run("mud add vulkan-validationlayers --profile dev -p render", has=["in the dev profile only"])
    me.run("mud build --release", has=["Skipping `vulkan-validationlayers`", "Finished release"],
           lacks=["Building vulkan-validationlayers"])
    me.run("mud remove vulkan-validationlayers -p render", has=["Removing vulkan-validationlayers"])

    # The same library, asked for differently in a second member.
    me.write("editor/mud.toml", manifest(me, "editor").replace(
        "[dependencies]\n", '[dependencies]\nglfw = { version = "3", options = { GLFW_BUILD_WAYLAND = false } }\n'))
    me.run("mud build", code=2, has=["`editor` and `platform` ask for `glfw` in different ways", "[overrides]"])
    me.run("mud remove glfw -p editor", has=["Removing glfw"])
    me.run("mud add glfw -p editor", has=["Adding glfw"])
    me.run("mud build", has=["Finished dev"])

    # For somebody else.
    me.run("mud install --prefix dist -p editor", has=["Installing `editor`"], lacks=["bin/game", "include/"])
    launcher = {"windows": r"Start-Process -Wait .\dist\bin\editor.exe report.txt", "linux": "dist/bin/editor report.txt",
                "macos": "dist/editor.app/Contents/MacOS/editor report.txt"}[SYSTEM]
    reports(me, launcher, "640 wide", "Vulkan: ", "a ball on a table", "watched by nobody")
    shutil.rmtree(me.cwd / "dist")
    me.breaks("engine/render/src/gpu.cpp", "volkInitialize();", "volkInitialise();", ["volkInitialise"])
    me.run("mud update", has=["up to date"])
    me.run("mud clean", has=["Removing"])
    me.run("mud build", has=["Finished dev"], lacks=["Fetching", "Resolving"])
    me.run("mud test", has=["100% tests passed"])
