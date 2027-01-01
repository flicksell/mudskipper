"""Three packages in one repository: an engine, a game with a window that has files of its own, and an editor; a test
of one package that runs the program of it, and the version of each in its code."""

import shutil

from person import SYSTEM, WINDOWS

ENGINE_H = "#pragma once\n#include <string>\n\nnamespace engine {\nstd::string about();\nint frames(int seconds);\n}\n"
ENGINE_CPP = ('#include <engine/engine.hpp>\n\n#include "version.h"\n\n#include <rates.h>\n\nnamespace engine {\n'
              'std::string about() { return "engine " ENGINE_VERSION; }\nint frames(int seconds) { return seconds * RATE; }\n}\n')
GAME_CPP = ('#include <engine/engine.hpp>\n\n#include <filesystem>\n#include <fstream>\n#include <string>\n\n#include "version.h"\n\n'
            "int main(int, char** argv) {\n  std::ifstream in(std::filesystem::path(argv[0]).parent_path() / \"maps\" / \"cave.txt\");\n"
            "  std::string map;\n  std::getline(in, map);\n"
            "  std::ofstream(\"game.txt\") << \"game \" GAME_VERSION \", \" << engine::about() << \", \" << map << '\\n';\n}\n")
EDITOR_CPP = ('#include <engine/engine.hpp>\n\n#include <fstream>\n#include <iostream>\n\nint main(int argc, char** argv) {\n'
              "  if (argc < 2) {\n    std::cout << \"editor with \" << engine::about() << '\\n';\n    return 0;\n  }\n"
              "  std::ifstream in(argv[1]);\n  std::string map;\n  if (!std::getline(in, map)) return 1;\n"
              "  std::cout << map << \" is fine\\n\";\n}\n")


def add(me, member, text):
    path = f"{member}/mud.toml"
    me.write(path, (me.cwd / path).read_text(encoding="utf-8") + text)


def play(me):
    me.write("mud.toml", '[workspace]\nmembers = ["engine", "game", "editor"]\n')
    me.run("mud build", code=range(0, 3))  # before there is any of them
    me.run("mud new engine --lib")
    me.run("mud new game")
    me.run("mud new editor")
    me.run("mud test", has=["100% tests passed"])
    me.write("engine/include/engine/engine.hpp", ENGINE_H)
    me.write("engine/src/engine.cpp", ENGINE_CPP)
    me.write("engine/src/version.h.in", '#define ENGINE_VERSION "@PROJECT_VERSION@"\n')
    me.write("engine/extern/rates.h", "#define RATE 60\n")
    me.write("engine/tests/engine.cpp", '#include <engine/engine.hpp>\n\nint main() { return engine::frames(2) == 120 ? 0 : 1; }\n')
    me.run("mud build", code=1, has=["rates.h", "private-include"])
    add(me, "engine", '\n[lib]\nprivate-include = ["extern"]\n')
    me.run("mud test", code=1, has=["add.cpp"])  # the test that came with the package
    me.delete("engine/tests/add.cpp")
    me.run("mud test", has=["100% tests passed"])

    # The game, whose own template has the name of the engine's.
    me.write("game/src/main.cpp", GAME_CPP)
    me.write("game/src/version.h.in", '#define GAME_VERSION "@PROJECT_VERSION@"\n')
    me.write("game/maps/cave.txt", "a cave\n")
    me.run("mud build", code=1, has=["engine/engine.hpp", "mud add engine -p game"])
    me.run("mud add engine -p game", has=["Adding engine"])
    me.edit("game/mud.toml", '"0.1.0"', '"0.5.0"')
    add(me, "game", '\n[[bin]]\nname = "Cave"\nmain = "src/main.cpp"\ngui = true\nfiles = ["game/maps"]\n')
    me.run("mud build", code=2, has=["game/maps"])
    me.edit("game/mud.toml", '"game/maps"', '"maps"')
    me.run("mud run -p game", has=["Running"])
    me.run("cat game.txt", has=["game 0.5.0, engine 0.1.0, a cave"])

    me.write("editor/src/main.cpp", EDITOR_CPP)
    me.run("mud add engine -p editor", has=["Adding engine"])
    add(me, "editor", '\n[[test]]\nname = "opens-a-map"\nscript = ["{bin.editor}", "../game/maps/cave.txt"]\n'
        '\n[[test]]\nname = "game-too"\nscript = ["{bin.Cave}"]\n')
    me.run("mud test", code=2, has=["Cave"])  # a program of another package
    me.edit("editor/mud.toml", '\n[[test]]\nname = "game-too"\nscript = ["{bin.Cave}"]\n', "")
    me.run("mud test", has=["100% tests passed", "opens-a-map"])
    me.run("mud test -p editor", has=["100% tests passed"])
    me.run("mud test opens-a-map", has=["100% tests passed"])
    me.run("mud run", code=2, has=["-p"])
    me.run("mud run -p editor", has=["editor with engine 0.1.0"])
    me.run("mud run --bin editor", code=range(0, 3))

    # Each number on its own; a map that changes; work in the folder of one package.
    me.edit("engine/mud.toml", '"0.1.0"', '"0.2.0"')
    me.run("mud run -p editor", has=["editor with engine 0.2.0"])
    me.edit("game/maps/cave.txt", "a cave", "a deep cave")
    me.cd("game")
    me.run("mud run", has=["Running"])
    me.run("cat game.txt", has=["game 0.5.0, engine 0.2.0, a deep cave"])
    me.cd("../editor")
    me.run("mud test", has=["100% tests passed"])
    me.cd("..")

    # An editor with the same file name beside it as the game's, from another folder.
    me.write("editor/maps/blank.txt", "a blank\n")
    add(me, "editor", '\n[[bin]]\nname = "editor"\nmain = "src/main.cpp"\nfiles = ["maps"]\n')
    me.run("mud build", code=2, has=["maps"])
    me.edit("editor/mud.toml", 'files = ["maps"]', 'files = ["maps/blank.txt"]')
    me.run("mud build", has=["Finished dev"])

    me.run("mud install --prefix out", code=range(0, 3))
    me.run("mud install -p game --prefix out", has=["Cave"])
    me.run("mud install -p editor --prefix out", has=["Installing bin/editor"])
    for folder in (".mud", "game/.mud", "editor/.mud", "engine/.mud"):
        shutil.rmtree(me.cwd / folder, ignore_errors=True)
    me.say("\n(deletes .mud)")
    program = me.typed("out/Cave.app/Contents/MacOS/Cave" if SYSTEM == "macos" else "out/bin/Cave")
    me.run(f"Start-Process -Wait {program}" if WINDOWS else program)
    me.run("cat game.txt", has=["game 0.5.0, engine 0.2.0, a deep cave"])
    me.run(me.typed("out/bin/editor"), has=["editor with engine 0.2.0"])
    me.run("mud build --release -p game", has=["Finished release"])
    me.ends_the_day([])
