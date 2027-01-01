"""A box of small programs, one in each file of a folder, with what they share in another, in a folder whose name
has a space; old C beside C++, a list that the programs read, and one of them with a window."""

from person import SYSTEM, WINDOWS

BOX = """
[lib]
sources = ["common/*.cpp"]
include = ["common"]

[[bin]]
main = "tools/*.cpp"
files = ["data/words.txt"]

[[bin]]
main = "tools/*.c"
"""


def manifest(me):
    return (me.cwd / "mud.toml").read_text(encoding="utf-8")


def play(me):
    (me.cwd / "My Tools").mkdir()
    me.cd("My Tools")
    me.run("mud init", code=2, has=["--name"])
    me.run("mud init --name toolbox")
    created = manifest(me)
    me.delete("src/main.cpp")
    (me.cwd / "src").rmdir()
    me.take("common/lines.hpp", "common/lines.cpp", "tools/sort-lines.cpp", "tools/CountLines.cpp", "tools/legacy.c")
    me.write("data/words.txt", "pear\napple\nfig\n")

    me.run("mud build", code=range(0, 3))  # nothing says what is a program
    for wrong, right, has in (("[[bin]]\nmain = \"tools/*.cpp\"", "[bin]\nmain = \"tools/*.cpp\"", "[[bin]]"),
                              ("tools/*.cpp", "tool/*.cpp", "tool/*.cpp"), ("data/words.txt", "words.txt", "words.txt"),
                              ("main = \"tools/*.cpp\"", "main = [\"tools/*.cpp\"]", "string")):
        me.write("mud.toml", created + BOX.replace(wrong, right).replace("\n[[bin]]\nmain = \"tools/*.c\"\n", ""))
        me.run("mud build", code=2, has=[has])
    me.write("mud.toml", created + BOX)
    me.run("mud build", has=["Finished dev", "isolated"])
    me.run("mud run", code=2, has=["CountLines", "legacy", "sort-lines"])
    me.run("mud run --bin sort-lines", has=["apple\nfig\npear"])
    me.run("mud run --bin CountLines", has=["3 lines"])
    me.run("mud run --bin countlines", code=2, has=["CountLines"])
    me.run("mud run --bin CountLines -- data/words.txt", has=["3 lines"])
    me.run("mud run --bin legacy", has=["from 1994"])
    me.run("mud run --bin sort-lines", has=["apple"], lacks=["Building", "Configuring"])

    # A program more, one less, one with another name, and names that are none.
    me.write("tools/first.cpp", "#include <iostream>\n#include <lines.hpp>\n\n"
             "int main(int, char** argv) { std::cout << read_lines(beside(argv[0], \"words.txt\")).at(0) << '\\n'; }\n")
    me.run("mud run --bin first", has=["pear"])
    me.rename("tools/first.cpp", "tools/top.cpp")
    me.run("mud run --bin first", code=2, has=["top"])
    me.run("mud run --bin top", has=["pear"])
    if (me.cwd / ".mud/build/dev/bin" / ("first.exe" if WINDOWS else "first")).exists():
        me.say("\n(the program `first` is still in the build folder)")
    me.write("tools/helper.cpp", "int help() { return 1; }\n")
    me.run("mud build", code=1, has=["helper", "main", "tools/*.cpp"])
    me.edit("mud.toml", 'main = "tools/*.cpp"', 'main = ["tools/*.cpp", "!tools/helper.cpp"]')
    me.run("mud build", code=2, has=["main"])
    me.edit("mud.toml", 'main = ["tools/*.cpp", "!tools/helper.cpp"]', 'main = "tools/*.cpp"')
    me.rename("tools/helper.cpp", "common/helper.cpp")
    me.run("mud build", has=["Finished dev"])
    me.write("tools/old tool.cpp", "int main() {}\n")
    me.run("mud build", code=2, has=["old tool"])
    me.delete("tools/old tool.cpp")
    me.write("tools/legacy.cpp", "int main() {}\n")
    me.run("mud build", code=2, has=["legacy"])
    me.delete("tools/legacy.cpp")
    me.run("mud build", has=["Finished dev"])

    # The list of words changes, also while a program has it open for itself.
    me.edit("data/words.txt", "fig\n", "fig\nquince\n")
    me.run("mud run --bin CountLines", has=["4 lines"])
    me.run("mud run --bin CountLines --release", has=["4 lines"])

    # One of them with a window, one with a definition of its own.
    me.write("mud.toml", created + BOX + '\n[[bin]]\nname = "Words"\nmain = "apps/words.cpp"\ngui = true\n'
             'files = ["data/words.txt"]\n')
    me.write("apps/words.cpp", "#include <fstream>\n#include <lines.hpp>\n\nint main(int, char** argv) {\n"
             "  std::ofstream(\"seen.txt\") << read_lines(beside(argv[0], \"words.txt\")).size() << \" words\\n\";\n}\n")
    me.run("mud run --bin Words", has=["Running"])
    me.run("cat seen.txt", has=["4 words"])
    me.edit("mud.toml", 'main = "tools/*.c"', 'main = "tools/*.c"\ndefines = ["LEGACY"]')
    me.run("mud run --bin legacy", has=["from 1994, LEGACY"])
    me.write("other/words.txt", "x\n")
    me.edit("mud.toml", 'gui = true\nfiles = ["data/words.txt"]', 'gui = true\nfiles = ["other/words.txt"]')
    me.run("mud build", code=2, has=["words.txt"])
    me.edit("mud.toml", 'files = ["other/words.txt"]', 'files = ["data/words.txt"]')

    # Tests that are scripts alone: each program is run.
    me.write("mud.toml", manifest(me) + '\n[[test]]\nname = "count"\nscript = ["{bin.CountLines}", "data/words.txt"]\n\n'
             '[[test]]\nname = "sorted"\nscript = ["{bin.sort-lines}"]\n')
    me.run("mud test", has=["100% tests passed", "count", "sorted"])
    me.run("mud test count -v", has=["4 lines"])

    me.run('mud install --prefix "../for the office"', has=["Installing bin/CountLines", "Installing bin/legacy",
                                                            "Words.app" if SYSTEM == "macos" else "Installing bin/Words"])
    me.cd("..")
    me.run('& ".\\for the office\\bin\\sort-lines.exe"' if WINDOWS else '"for the office/bin/sort-lines"',
           has=["apple\nfig\npear\nquince"])
    me.cd("My Tools")
    me.ends_the_day([])
