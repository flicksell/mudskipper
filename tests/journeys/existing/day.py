"""A CMake project from GitHub: built as it is, then one of its libraries, and another, taken from mud."""

PROJECT = "https://github.com/ArthurSonzogni/json-tui"  # a JSON viewer; its libraries come by FetchContent
TARGETS = """
find_package(fmt REQUIRED)
add_executable(json-count src/count.cpp)
target_link_libraries(json-count PRIVATE nlohmann_json::nlohmann_json fmt::fmt)
"""


def play(me):
    me.run(f"git clone -q --depth 1 --branch v1.4.2 {PROJECT}", code=0)
    me.cd("json-tui")
    me.run("mud build", has=["Finished dev"])
    me.run("mud run -- --version", has=["1.4.2"], lacks=["Building", "Configuring"])
    me.run("mud run -- --help", has=["A JSON terminal UI"])
    me.run("git status --short", lacks=["mud", "M "])
    me.run("mud status", has=["ftxui", "nlohmann_json"])
    me.run("mud tree", has=["ftxui"])

    me.run("mud add nlohmann-json", has=["Creating mud.toml for `json-tui`", "Adding nlohmann-json"])
    me.run("mud build", has=["Finished dev"])
    me.run("mud run -- --version", has=["1.4.2"])
    me.run("mud status", has=["nlohmann-json", "mud store 3.12.0"])
    me.edit("mud.toml", 'root = "CMakeLists.txt"\n', 'root = "CMakeLists.txt"\noptions = { JSON_TUI_BUILD_TESTS = true }\n')
    me.run("mud test", has=["100% tests passed"])

    me.run("mud add fmt", has=["Adding fmt"])
    me.take("src/count.cpp")
    me.edit("CMakeLists.txt", "\n# Tests\n", TARGETS + "\n# Tests\n")
    me.write("sample.json", '{"name": "fish", "fins": [1, 2, 3]}\n')
    me.run("mud run --bin json-count", has=["4 values"])
    me.run("mud run --bin json-tui -- --version", has=["1.4.2"])
    me.run("mud build --release", has=["Finished release"])
    me.run("mud update", has=["up to date"])

    me.rename("src/mytoggle.cpp", "src/toggle.cpp")
    me.edit("CMakeLists.txt", "src/mytoggle.cpp", "src/toggle.cpp")
    me.run("mud build", has=["toggle.cpp", "Finished dev"])
    me.breaks("src/count.cpp", "json.flatten()", "json.flaten()", ["flaten"])
    me.run("mud remove nlohmann-json", has=["Removing nlohmann-json"])
    me.run("mud build", has=["Finished dev"])
    me.run("mud run --bin json-count", has=["4 values"])
    me.ends_the_day(packages=["ftxui", "fmt"])
