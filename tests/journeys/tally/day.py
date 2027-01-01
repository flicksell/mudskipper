"""A command-line tool with a library part: its version from a template, a header folder of its own, tests with
arguments and one that runs the program, and files that are left out."""

import os
import shutil

from person import WINDOWS, git

PYTHON = "python3"
TEST = """
[[test]]
name = "short"
main = "tests/file.cpp"
args = ["short.txt", "3"]
folder = "tests/data"
"""
SPEC = f"""
[[test]]
name = "spec"
script = ["{PYTHON}", "tests/spec.py", "{{bin.tally}}"]
"""
LIB = """
[lib]
private-include = ["extern"]
"""


def manifest(me):
    return (me.cwd / "mud.toml").read_text(encoding="utf-8")


def python_at(me):
    """The Python of the machine, where its installer puts it: on Windows behind the Store's stand-in."""
    found = shutil.which("python" if WINDOWS else PYTHON)
    if found:
        me.env["PATH"] += os.pathsep + os.path.dirname(found)


def play(me):
    me.run("mud new tally")
    me.cd("tally")
    created = manifest(me)
    me.take("src/main.cpp", "src/count.cpp", "include/tally/count.hpp", "extern/letters.h")

    # A header in a folder that nobody looks in, and a template in the wrong one.
    me.run("mud build", code=1, has=["letters.h", "private-include"])
    me.write("mud.toml", created + "\n[lib]\nprivate-includes = [\"extern\"]\n")
    me.run("mud build", code=2, has=["private-include"])
    me.write("mud.toml", created + "\n[lib]\nprivate-include = [\"exetrn\"]\n")
    me.run("mud build", code=2, has=["exetrn"])
    me.write("mud.toml", created + LIB)
    me.write("version.h.in", (me.files / "src/version.h.in").read_text(encoding="utf-8"))
    me.run("mud build", code=1, has=["version.h", "version.h.in"])
    me.delete("version.h.in")
    me.take("src/version.h.in")
    me.edit("src/version.h.in", "@PROJECT_VERSION@", "@PROJECT_VERSON@")
    me.run("mud build", code=2, has=["@PROJECT_VERSON@", "`@PROJECT_VERSION@`"])
    me.edit("src/version.h.in", "@PROJECT_VERSON@", "@VERSION@")
    me.run("mud build", code=2, has=["@VERSION@", "`@PROJECT_VERSION@`"])
    me.edit("src/version.h.in", "@VERSION@", "@PROJECT_VERSION@")
    me.run("mud run -- --version", has=["tally 0.1.0 (unknown)"])

    # The version and the commit move.
    git(me.cwd, "init", "-q")
    git(me.cwd, "add", ".")
    git(me.cwd, "commit", "-q", "-m", "count words")
    me.say("\n(makes a git repository and commits)")
    me.run("mud run -- --version", has=["tally 0.1.0 ("], lacks=["unknown"])
    me.run("git log -1 --format=%H")
    me.edit("mud.toml", '"0.1.0"', '"0.2.0"')
    me.run("mud run -- --version", has=["tally 0.2.0 ("])
    me.run("mud run -- --version", has=["tally 0.2.0 ("], lacks=["Building", "Configuring"])
    me.edit("mud.toml", '"0.2.0"', '"0.2.0-rc.1"')
    me.run("mud run -- --version", has=["tally 0.2.0 ("])
    me.edit("src/version.h.in", "@PROJECT_VERSION@", "@MUD_PACKAGE_VERSION@")
    me.run("mud run --release -- --version", has=["tally 0.2.0-rc.1 ("])
    me.edit("mud.toml", '"0.2.0-rc.1"', '"0.2.0"')

    # The template gets another name, and the code is forgotten.
    me.rename("src/version.h.in", "src/about.h.in")
    me.run("mud build", code=1, has=["version.h"])
    me.edit("src/count.cpp", '"version.h"', '"about.h"')
    me.run("mud run -- --version", has=["tally 0.2.0 ("])
    me.edit("src/count.cpp", '"about.h"', "<about.h>")
    me.run("mud build", has=["Finished dev", 'write `"about.h"`'])
    me.edit("src/count.cpp", "<about.h>", '"about.h"')

    # What it counts, and what a slip in the command says.
    me.take("tests/data/short.txt")
    me.run("mud run -- tests/data/short.txt", has=["2 lines, 3 words"])
    me.run("mud run tests/data/short.txt", code=2, has=["--"])
    me.run("mud run -- nothing.txt", code=1, has=["no such file"])

    # Tests: one that needs a file, each slip, and the others that are not to be lost.
    me.take("tests/file.cpp", "tests/empty.cpp")
    me.run("mud test", code=1, has=["give me a file", "1 tests failed"])
    for wrong, right, has in (('args = ["short.txt", "3"]', 'args = "short.txt 3"', "array"),
                              ('args = ["short.txt", "3"]', 'arguments = ["short.txt", "3"]', "args"),
                              ('folder = "tests/data"', 'folder = "test/data"', "test/data"),
                              ('folder = "tests/data"', 'directory = "tests/data"', "folder")):
        me.write("mud.toml", created.replace("0.1.0", "0.2.0") + LIB + TEST.replace(wrong, right))
        me.run("mud test", code=2, has=[has])
    me.write("mud.toml", created.replace("0.1.0", "0.2.0") + LIB + TEST)
    me.run("mud test", has=["100% tests passed", "short"])
    both = created.replace("0.1.0", "0.2.0") + LIB + TEST + '\n[[test]]\nmain = "tests/*.cpp"\n'
    me.write("mud.toml", both)
    me.run("mud test", has=["100% tests passed out of 2", "short", "empty"])  # file.cpp is a test already
    me.run("mud test short", has=["100% tests passed"], lacks=["empty"])
    me.run("mud test shrot", code=2, has=["shrot", "short"])
    me.edit("mud.toml", '"short.txt", "3"', '"short.txt", "4"')
    me.run("mud test", code=1, has=["short.txt has 3 words"])
    me.edit("mud.toml", '"short.txt", "4"', '"short.txt", "3"')

    # A script that runs the program.
    python_at(me)
    me.take("tests/spec.py")
    for wrong, right, has in (("{bin.tally}", "{bin.tallly}", "tally"), ("{bin.tally}", "{tally}", "{tally}"),
                              ("tests/spec.py", "tests/specs.py", "tests/specs.py"),
                              (f'"{PYTHON}", "tests/spec.py"', '"spec.py"', "no such program on your PATH"),
                              (f'["{PYTHON}", "tests/spec.py", "{{bin.tally}}"]', f'"{PYTHON} tests/spec.py {{bin.tally}}"',
                               "array")):
        me.write("mud.toml", both + SPEC.replace(wrong, right))
        me.run("mud test", code={1, 2}, has=[has])
    me.write("mud.toml", both + SPEC)
    me.run("mud test", has=["100% tests passed", "spec"])
    me.run("mud test spec --release", has=["100% tests passed"])
    me.edit("src/main.cpp", " words\\n", " word\\n")
    me.run("mud test spec", code=1, has=["3 word"])
    me.edit("src/main.cpp", " word\\n", " words\\n")
    me.run("mud test", has=["100% tests passed"])

    if not WINDOWS:  # one at the top of the project
        me.write("check.sh", "#!/bin/sh\ntest -f mud.toml\n")
        me.run("chmod +x check.sh")
        me.write("mud.toml", both + SPEC + '\n[[test]]\nname = "check"\nscript = ["./check.sh"]\n')
        me.run("mud test check", has=["100% tests passed"])
        me.write("mud.toml", both + SPEC)

    # An old file that no longer compiles, left out of the library.
    me.write("src/old/count_v1.cpp", "#error not for years\n")
    me.run("mud build", code=1, has=["not for years"])
    for wrong, has in (('exclude = ["src/old"]', "!"), ('sources = ["!src/old"]', "src/old/**"),
                       ('sources = ["!src/odl/**"]', "src/odl")):
        me.write("mud.toml", (both + SPEC).replace(LIB, LIB + wrong + "\n"))
        me.run("mud build", code=2, has=[has])
    me.write("mud.toml", (both + SPEC).replace(LIB, LIB + 'sources = ["!src/old/**"]\n'))
    me.run("mud test", has=["100% tests passed"])

    # A header that is called as one of the system's.
    me.write("src/signal.h", "#pragma once\nvoid on_interrupt();\n")
    me.write("src/interrupt.cpp", '#include <signal.h>\n\n#include "signal.h"\n\n#include <cstdlib>\n\n'
             "static void stop(int) { std::_Exit(130); }\nvoid on_interrupt() { signal(SIGINT, stop); }\n")
    if WINDOWS:  # the page says to give it another name there
        me.run("mud build", code=1, has=["`src/signal.h`", "another name"])
        me.rename("src/signal.h", "src/interrupt.h")
        me.edit("src/interrupt.cpp", '"signal.h"', '"interrupt.h"')
    me.run("mud build", has=["Finished dev"], lacks=["warning"])

    # Used elsewhere.
    me.run("mud install --prefix ../tools", has=["Installing bin/tally"])
    me.cd("..")
    me.write("note.txt", "a b c d\n")
    me.run(f"{me.typed('tools/bin/tally')} note.txt", has=["1 lines, 4 words"])
    me.run(f"{me.typed('tools/bin/tally')} --version", has=["tally 0.2.0 ("], lacks=["unknown"])
    me.cd("tally")
    shutil.rmtree(me.cwd / ".mud")
    me.say("\n(deletes .mud)")
    me.run("mud test", has=["100% tests passed"])
    me.ends_the_day([])
