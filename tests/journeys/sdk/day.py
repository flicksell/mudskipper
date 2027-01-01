"""A vendor's SDK: compiled files and a header, in the project at first and then wherever each person has it."""

import os
import shutil
import subprocess

from person import SYSTEM

FOLDER = {"windows": "x64", "linux": "x86_64", "macos": "macos"}[SYSTEM]
STATIC = """
[build]
defines = ["BEACON_STATIC"]

[dependencies.beacon]
path = "vendor/beacon/core"
include = ["inc"]

[dependencies.beacon.windows]
libs = ["lib/x64/beacon_static.lib"]
debug-libs = ["lib/x64/beacon_staticL.lib"]

[dependencies.beacon.macos]
libs = ["lib/macos/libbeacon.a"]
debug-libs = ["lib/macos/libbeaconL.a"]

[dependencies.beacon.linux]
libs = ["lib/x86_64/libbeacon.a"]
debug-libs = ["lib/x86_64/libbeaconL.a"]
"""
SHARED = """
[dependencies.beacon]
path = "vendor/beacon/core"
include = ["inc"]

[dependencies.beacon.windows]
libs = ["lib/x64/beacon.lib", "lib/x64/beacon.dll"]
debug-libs = ["lib/x64/beaconL.lib", "lib/x64/beaconL.dll"]

[dependencies.beacon.macos]
libs = ["lib/macos/libbeacon.dylib"]
debug-libs = ["lib/macos/libbeaconL.dylib"]

[dependencies.beacon.linux]
libs = ["lib/x86_64/libbeacon.so"]
debug-libs = ["lib/x86_64/libbeaconL.so"]
"""
DEBUG_FILE = {"windows": "beaconL.dll", "linux": "libbeaconL.so.3", "macos": "libbeaconL.3.dylib"}[SYSTEM]


def made_by_the_vendor(me, version, year):
    """The SDK as its maker ships it: built somewhere else, some time ago."""
    made = me.cwd / f"lighthouse-{version}"
    shutil.copytree(me.files / "vendor", made / "sources")
    sdk = made / "beacon" / "core"
    for build in ("Release", "Debug"):
        for command in (["-S", "sources", "-B", build, f"-DVERSION={version}", f"-DCMAKE_BUILD_TYPE={build}"],
                        ["--build", build, "--config", build],
                        ["--install", build, "--config", build, "--prefix", str(sdk)]):
            subprocess.run([shutil.which("cmake"), *command], cwd=made, check=True, stdout=subprocess.DEVNULL)
    (sdk / "lib").rename(sdk / "files")
    (sdk / "lib").mkdir()
    (sdk / "files").rename(sdk / "lib" / FOLDER)
    then = (year - 1970) * 365.25 * 86400
    for path in sdk.rglob("*"):
        if path.is_file() and not path.is_symlink():
            os.utime(path, (then, then))
    return made / "beacon"


def unpack(me, sdk, to):
    """The files of the SDK, with their dates, in place of an older one."""
    shutil.rmtree(to, ignore_errors=True)
    shutil.copytree(sdk, to, symlinks=True)
    me.say(f"\n(unpacks the SDK of {sdk.parent.name} into {to})")


def play(me):
    old = made_by_the_vendor(me, "3.1", 2024)
    new = made_by_the_vendor(me, "3.2", 2025)
    me.run("mud new tower")
    me.cd("tower")
    me.take("src/main.cpp", "tests/flashes.cpp")
    unpack(me, old, me.cwd / "vendor" / "beacon")
    created = (me.cwd / "mud.toml").read_text(encoding="utf-8")

    # The obvious command first.
    me.run("mud add beacon --path vendor/beacon/core", code=range(0, 3))
    me.run("mud build", code=range(1, 3), has=["beacon", "libs"])
    me.write("mud.toml", created)

    # The static files, for dev and for release.
    me.write("mud.toml", created + STATIC)
    me.run("mud run", has=["beacon 3.1 (header 3.1), static debug", "ahoy: 8 flashes", "isolated, with 1 prebuilt"])
    me.run("mud run --release", has=["beacon 3.1 (header 3.1), static release"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud status", has=["beacon", "prebuilt: vendor/beacon/core"])
    me.run("mud tree", has=["beacon"])
    me.run("mud update")  # mud.lock still has what the first command asked for
    me.run("mud update", has=["up to date"])
    unpack(me, new, me.cwd / "vendor" / "beacon")
    me.run("mud run", has=["beacon 3.2 (header 3.2), static debug"])
    unpack(me, old, me.cwd / "vendor" / "beacon")

    # The shared ones.
    me.write("mud.toml", created + SHARED)
    me.run("mud run", has=["beacon 3.1 (header 3.1), shared debug"])
    me.run(me.program("tower"), has=["shared debug"])
    me.run("mud run --release -- sos", has=["shared release", "sos: 6 flashes"])
    me.run(me.program("tower", "release"), has=["shared release"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud test --release", has=["100% tests passed"])
    me.run("mud run", has=["shared debug"], lacks=["Configuring"])

    # The vendor's next version comes, unpacked over the last. Its files are older than the build.
    unpack(me, new, me.cwd / "vendor" / "beacon")
    me.run("mud run", has=["beacon 3.2 (header 3.2), shared debug"])
    me.run("mud run --release", has=["beacon 3.2 (header 3.2), shared release"])
    me.run("mud test", has=["100% tests passed"])
    unpack(me, old, me.cwd / "vendor" / "beacon")
    me.run("mud run", has=["beacon 3.1 (header 3.1), shared debug"])

    # A file that is missing, a name with a slip, and a folder that is not there.
    lost = me.cwd / "vendor" / "beacon" / "core" / "lib" / FOLDER / DEBUG_FILE
    kept = lost.read_bytes()
    lost.unlink()
    me.say(f"\n(loses {DEBUG_FILE})")
    me.run("mud run", code=range(1, 3), has=["beaconL", "vendor"])
    lost.write_bytes(kept)
    me.run("mud run", has=["shared debug"])
    name = {"windows": "beaconL.lib", "linux": "libbeaconL.so", "macos": "libbeaconL.dylib"}[SYSTEM]
    me.edit("mud.toml", name, name.replace("L.", "Debug."))
    me.run("mud build", code=range(1, 3), has=[name.replace("L.", "Debug.")])
    me.write("mud.toml", created + SHARED.replace('include = ["inc"]', 'include = ["include"]'))
    me.run("mud build", code=range(1, 3), has=["include", "beacon"])
    me.write("mud.toml", created + SHARED)
    me.run("mud build", has=["Finished dev"])

    # It may not be in the repository: each of us has it somewhere else.
    places = me.cwd.parent
    shutil.move(me.cwd / "vendor" / "beacon", places / "Lighthouse SDK")
    me.say(f"\n(moves the SDK to {places / 'Lighthouse SDK'})")
    me.run("mud build", code=range(1, 3), has=["vendor/beacon/core"])
    me.edit("mud.toml", 'path = "vendor/beacon/core"', 'path = "$env{BEACON_SDK}/core"')
    me.run("mud build", code=range(1, 3), has=["BEACON_SDK", "not set"])
    setting(me, "BEACON_SDK", str(places / "Lighthouse SDK"))
    me.run("mud run", has=["beacon 3.1 (header 3.1), shared debug", "isolated but for 1"])
    me.run("mud run -v", has=["shared debug"], lacks=["Configuring", "Building CXX", "Linking CXX"])
    me.run("mud status", has=["prebuilt:", "BEACON_SDK"])
    unpack(me, new, places / "sdks" / "beacon-3.2")
    setting(me, "BEACON_SDK", str(places / "sdks" / "beacon-3.2"))
    me.run("mud run", has=["beacon 3.2 (header 3.2), shared debug"])
    me.run(me.program("tower"), has=["beacon 3.2"])
    setting(me, "BEACON_SDK", str(places / "nowhere"))
    me.run("mud run", code=range(1, 3), has=["nowhere", "BEACON_SDK"])
    setting(me, "BEACON_SDK", str(places / "sdks" / "beacon-3.2"))
    me.run("mud test", has=["100% tests passed"])

    # To a customer, who has no SDK.
    me.run("mud install --prefix out", has=["Installing bin/tower", "beacon"])
    me.run("mud install --prefix out-debug --profile dev", has=["Installing bin/tower", "beaconL"])
    shutil.move(me.cwd / "out", places / "customer")
    (places / "sdks").rename(places / "sdks-away")
    (me.cwd / ".mud").rename(me.cwd / "mud-away")
    me.say("\n(gives `out` to the customer, on whose machine there is no SDK and no build folder)")
    me.cd("../customer")
    me.run(me.typed("bin/tower") + " sos", has=["beacon 3.2 (header 3.2), shared release", "sos: 6 flashes"])
    me.cd("../tower")
    (places / "sdks-away").rename(places / "sdks")
    (me.cwd / "mud-away").rename(me.cwd / ".mud")
    me.say("\n(back at the project)")
    me.run("mud build", has=["Finished dev"])
    me.ends_the_day(["beacon"])

    # Only for our own checks: nothing of it is in the release.
    me.edit("mud.toml", 'include = ["inc"]', 'include = ["inc"]\nprofiles = ["dev"]')
    me.write("src/main.cpp", (me.files / "workshop/main.cpp").read_text(encoding="utf-8"))
    me.run("mud run", has=["checked by beacon 3.2"])
    me.run("mud run --release", code=1, has=["flashes.cpp", "belongs to `beacon`"])  # a test needs it
    me.delete("tests/flashes.cpp")
    me.run("mud run --release", has=["not checked", "Skipping `beacon`"])
    me.run("mud install --prefix out2", has=["Installing bin/tower"], lacks=["beacon."])
    me.run("mud remove beacon", has=["Removing beacon"])
    me.run("mud run", has=["not checked"])
    me.say((me.cwd / "mud.toml").read_text(encoding="utf-8"))

    # Our own library around it, used by two programs of a workspace.
    me.cd("..")
    (me.cwd / "harbour").mkdir()
    me.cd("harbour")
    unpack(me, old, me.cwd / "vendor" / "beacon")
    me.write("mud.toml", '[workspace]\nmembers = ["signals", "horn"]\n')
    me.run("mud new signals --lib")
    me.run("mud new horn")
    me.write("signals/include/signals/signals.hpp", "#pragma once\n\n#include <string>\n\nnamespace signals {\n"
             "std::string describe();\nint add(int a, int b);\n}  // namespace signals\n")
    me.write("signals/src/signals.cpp", "#include <signals/signals.hpp>\n\n#include <beacon.h>\n\nnamespace signals {\n"
             'std::string describe() { return std::string("beacon ") + beacon_version() + ", " + beacon_kind(); }\n'
             "int add(int a, int b) { return a + b; }\n}  // namespace signals\n")
    me.write("horn/src/main.cpp", "#include <signals/signals.hpp>\n\n#include <iostream>\n\n"
             'int main() { std::cout << signals::describe() << "\\n"; }\n')
    me.write("signals/mud.toml", (me.cwd / "signals" / "mud.toml").read_text(encoding="utf-8")
             + SHARED.replace('"vendor/', '"../vendor/'))
    me.run("mud add signals -p horn", has=["Adding signals"])
    me.run("mud run -p horn", has=["beacon 3.1, shared debug"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud run -p horn --release", has=["beacon 3.1, shared release"])
    me.run("mud tree", has=["signals", "beacon"])
    me.run("mud status", has=["beacon", "prebuilt"])
    me.run("mud install -p horn --prefix out", has=["Installing bin/horn", "beacon"])
    me.run("mud install -p signals --prefix sdk", code=range(0, 3))
    (me.cwd / "vendor").rename(me.cwd / "vendor-away")
    me.say("\n(renames vendor to vendor-away)")
    me.run(me.typed("out/bin/horn"), has=["beacon 3.1, shared release"])


def setting(me, name, value):
    me.env[name] = value
    me.say(f"\n(sets {name} to {value})")
