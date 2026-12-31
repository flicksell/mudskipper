"""Temporary: what an installed mud 0.1.1 makes of the index's new entry for GoogleTest."""

import os
import shutil
import tarfile
import urllib.request
import zipfile
from pathlib import Path

from person import SYSTEM, WINDOWS

TEST = "#include <gtest/gtest.h>\nTEST(Sum, Adds) { EXPECT_EQ(1 + 1, 2); }\n"
OWN = ("#include <cstdio>\n" + TEST + "int main(int c, char** v) {\n  std::puts(\"my own main\");\n"
       "  testing::InitGoogleTest(&c, v);\n  return RUN_ALL_TESTS();\n}\n")
MOCK = ("#include <gmock/gmock.h>\nstruct Door { virtual ~Door() = default; virtual int open() = 0; };\n"
        "struct MockDoor : Door { MOCK_METHOD(int, open, (), (override)); };\n"
        "TEST(Door, Opens) {\n  MockDoor door;\n  EXPECT_CALL(door, open()).WillOnce(testing::Return(3));\n"
        "  EXPECT_EQ(door.open(), 3);\n}\n")
OWN_MOCK = "#include <cstdio>\n" + MOCK + ("int main(int c, char** v) {\n  std::puts(\"my own main\");\n"
                                         "  testing::InitGoogleMock(&c, v);\n  return RUN_ALL_TESTS();\n}\n")
PASSED = "100% tests passed"


def installed(me):
    """The released program, first on PATH."""
    given = os.environ.get("INSTALLED_MUD")
    folder = me.cwd.parent / "installed"
    folder.mkdir()
    if given:
        shutil.copy2(given, folder / "mud")
    else:
        target = {"linux": "x86_64-unknown-linux-musl.tar.gz", "macos": "universal-apple-darwin.tar.gz",
                  "windows": "x86_64-pc-windows-msvc.zip"}[SYSTEM]
        file = folder / target
        urllib.request.urlretrieve(f"https://github.com/flicksell/mudskipper/releases/download/v0.1.1/mud-{target}", file)
        with (zipfile.ZipFile(file) if WINDOWS else tarfile.open(file)) as archive:
            archive.extractall(folder)
    name = "mud.exe" if WINDOWS else "mud"
    found = next(path for path in folder.rglob(name) if path.is_file())
    me.env["PATH"] = str(found.parent) + os.pathsep + me.env["PATH"]


def play(me):
    new = me.env.get("MUD_INDEX") or os.environ["MUD_INDEX"]
    old = os.environ.get("OLD_INDEX", "https://github.com/flicksell/mudskipper-index#main")
    installed(me)
    me.env["MUD_HOME"] = str(me.cwd.parent.parent / "proof-home")
    me.run("mud --version", has=["mud 0.1.1"])

    # Projects from before the change, with a main() of their own: one for GoogleTest, one for GoogleMock.
    me.env["MUD_INDEX"] = old
    for name, test, targets in (("plain", OWN, None), ("mocks", OWN_MOCK, '["GTest::gmock"]')):
        me.run(f"mud new {name}")
        me.cd(name)
        me.run("mud add googletest --dev", has=["Adding googletest 1.18.0"])
        if targets:
            me.edit("mud.toml", 'googletest = "1.18.0"', f'googletest = {{ version = "1.18.0", targets = {targets} }}')
        me.write("tests/own.cpp", test)
        me.run("mud test", has=[PASSED])
        me.cd("..")

    # The index has changed: nothing is built again, the lock file stays, a new clone works too.
    me.env["MUD_INDEX"] = new
    for name in ("plain", "mocks"):
        me.cd(name)
        lock = (me.cwd / "mud.lock").read_bytes()
        me.run("mud index update", code={0})
        me.run("mud test", has=[PASSED], lacks=["Building", "Configuring"])
        shutil.rmtree(me.cwd / ".mud")
        me.run("mud test", has=[PASSED])
        if (me.cwd / "mud.lock").read_bytes() != lock:
            me.problem("mud test", "mud.lock changed")
        # And when it is taken up.
        me.run("mud update")
        me.run("mud test", has=[PASSED])
        me.run(me.program("test_own"), has=["my own main"])
        me.say((me.cwd / "mud.lock").read_text(encoding="utf-8"))
        if name == "plain":
            me.write("tests/none.cpp", TEST)
            me.run("mud test", has=[PASSED, "none"])
        me.cd("..")

    # A project started after it: tests with a main() of their own beside tests without.
    me.run("mud new fresh")
    me.cd("fresh")
    me.run("mud add googletest --dev", has=["Adding googletest 1.18.0"])
    me.write("tests/own.cpp", OWN)
    me.write("tests/none.cpp", TEST)
    me.run("mud test", has=[PASSED, "own", "none"])
    me.run(me.program("test_own"), has=["my own main"])
    me.run("mud test --release", has=[PASSED])
    me.edit("mud.toml", 'googletest = "1.18.0"', 'googletest = { version = "1.18.0", targets = ["GTest::gmock_main"] }')
    me.write("tests/mock.cpp", MOCK)
    me.write("tests/own_mock.cpp", OWN_MOCK)
    me.run("mud test", has=[PASSED])
    me.run(me.program("test_own_mock"), has=["my own main"])
