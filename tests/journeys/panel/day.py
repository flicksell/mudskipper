"""A tool with an immediate-mode interface: a window through GLFW and OpenGL, laid out without being shown."""

from person import SYSTEM

# As docs/libraries/imgui.md says, from the example it points to.
RECIPE = """
# The two backends the program uses, besides the core.
[dependencies.imgui.sources]
files = ["imgui*.cpp", "backends/imgui_impl_glfw.cpp", "backends/imgui_impl_opengl3.cpp"]
include = [".", "backends"]
headers = ["*.h", "backends/imgui_impl_glfw.h", "backends/imgui_impl_opengl3*.h"]
deps = ["glfw"]
"""
PACKAGES = "sudo apt-get install -y xorg-dev libwayland-dev libxkbcommon-dev libegl-dev libgl-dev"


def play(me):
    me.run("mud new mixer")
    me.cd("mixer")
    me.run("mud search imgui", has=["imgui ", "implot "])
    me.run("mud add imgui glfw", has=["Adding imgui", "Adding glfw"])
    me.take("include/mixer/panel.hpp", "src/panel.cpp", "src/offscreen.cpp", "src/main.cpp")
    if SYSTEM == "linux":
        me.run(f"sudo apt-get update && {PACKAGES}")
    me.run("mud build", code=1, has=["imgui_impl_glfw.h"])  # the entry builds the core only
    text = (me.cwd / "mud.toml").read_text(encoding="utf-8")
    line = next(line for line in text.splitlines() if line.startswith("imgui"))
    me.edit("mud.toml", line, line.replace("imgui =", "imgui.version ="))
    me.write("mud.toml", (me.cwd / "mud.toml").read_text(encoding="utf-8") + RECIPE)
    me.run("mud build", has=["Finished dev", "isolated"])
    me.run("mud run -- --offscreen", has=["the panel is laid out"])

    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.take("tests/panel.cpp")
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add implot", has=["Adding implot"])
    me.take("src/panel.cpp", "src/offscreen.cpp", version="later")
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run -- --offscreen", has=["the panel is laid out"])
    me.run("mud build --release", has=["Finished release"])
    me.run(f"{me.program('mixer', 'release')} --offscreen", has=["the panel is laid out"])
    me.run("mud update", has=["up to date"])
    me.run("mud remove implot", has=["Removing implot"])
    me.take("src/panel.cpp", "src/offscreen.cpp")
    me.run("mud build", has=["Finished dev"])

    me.rename("src/offscreen.cpp", "src/unseen.cpp")
    me.run("mud build", has=["unseen.cpp", "Finished dev"])
    me.take("src/bin/imgui-version.cpp")
    me.run("mud run --bin imgui-version", has=["built with Dear ImGui"])
    me.breaks("src/panel.cpp", "ImGui::SameLine();", "ImGui::Sameline();", ["Sameline"])
    me.ends_the_day(packages=["imgui", "glfw", "doctest"])
