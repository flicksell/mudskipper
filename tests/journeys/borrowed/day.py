"""Small programs with libraries that the machine has already: installed ones, the system's own, and back to those of mud.

On Linux packages are installed and removed with `sudo apt-get`, on macOS with Homebrew: another machine,
which has not got the library, is this one after that."""

from person import SYSTEM, WINDOWS

SYSTEM_LIBRARIES = """
[dependencies.platform]
from-machine = true
windows = { libs = ["ws2_32"] }
macos = { libs = ["CoreFoundation", "IOKit"] }
linux = { libs = ["crypt"] }
"""
PYTHON = """
[dependencies]
python = { from-machine = true, find = ["Python3"], components = ["Development"] }
"""


def started(me, name):
    me.run(f"mud new {name}")
    me.cd(name)
    me.write("src/main.cpp", (me.files / name / "main.cpp").read_text(encoding="utf-8"))


def more(me, text):
    me.write("mud.toml", (me.cwd / "mud.toml").read_text(encoding="utf-8") + text)


def play(me):
    squeeze(me)
    menu(me)
    digest(me)
    host(me)
    answer(me)
    stamp(me)


def squeeze(me):
    """zlib: the index has it, Linux and macOS have it, Windows has not."""
    started(me, "squeeze")
    me.run("mud add zlib", has=["Adding zlib"])
    me.run("mud run", has=["Building zlib", "1000 bytes become", "isolated"], lacks=["isolated but"])
    me.run("mud add zlib --from-machine", code=2, has=["run `mud remove zlib` first"])
    me.run("mud remove zlib", has=["Removing zlib"])
    me.run("mud add zlib --from-machine", has=["Adding zlib from this machine", "`mud add zlib` has mud build"])
    if WINDOWS:
        me.run("mud run", code=1, has=["zlib", "this machine", "mud add zlib"])
    else:
        if SYSTEM == "linux":
            me.run("sudo apt-get update -qq && sudo apt-get install -y -qq zlib1g-dev")
        me.run("mud run", has=["Using zlib from this machine", "1000 bytes become", "isolated but for 1"])
        me.run("mud run", has=["1000 bytes become"], lacks=["Configuring", "Building"])
        me.run("mud status", has=["zlib", "this machine:", "not isolated", "mud add zlib"])
        me.run("mud tree", has=["zlib"])
        me.run("mud update", has=["up to date"])
        me.run("mud run --release", has=["1000 bytes become"])
        me.run("mud install --prefix out", has=["Installing bin/squeeze", *(["Leaving zlib out"] if SYSTEM == "linux" else [])],
               lacks=["Leaving"] if SYSTEM == "macos" else [])
        me.run(me.typed("out/bin/squeeze"), has=["1000 bytes become"])
    me.run("mud add zlib", has=["Adding zlib"])
    me.run("mud run", has=["1000 bytes become", "isolated"], lacks=["isolated but", "from this machine"])
    me.run("mud status", has=["zlib", "mud store", "isolated"], lacks=["this machine"])
    me.run("mud tree", has=["zlib"])
    me.run("mud remove zlib", has=["Removing zlib"])
    me.run("mud build", code=1)  # Linux and macOS have its header: only the link fails there
    me.run("mud add zlib@1.3.1 --from-machine", code=2, has=["leave out `@1.3.1`"])
    me.cd("..")


def menu(me):
    """tinyxml2: nobody has it until it is installed."""
    started(me, "menu")
    install = {"linux": "sudo apt-get install -y -qq libtinyxml2-dev", "macos": "brew install tinyxml2"}.get(SYSTEM)
    remove = {"linux": "sudo apt-get remove -y -qq libtinyxml2-dev", "macos": "brew uninstall tinyxml2"}.get(SYSTEM)
    me.run("mud add tinyxml2 --from-machine", has=["Adding tinyxml2 from this machine"])
    me.run("mud build", code=1, has=["tinyxml2", "this machine", "mud add tinyxml2"])
    if install:
        me.env["HOMEBREW_NO_AUTO_UPDATE"] = "1"
        me.run(install)
        me.run("mud run", has=["today: soup", "isolated but for 1"])
        me.run("mud status", has=["tinyxml2", "this machine:"])
        # Named by its pkg-config module instead.
        me.edit("mud.toml", "tinyxml2 = { from-machine = true }",
                'xml = { from-machine = true, pkg-config = ["tinyxml2"] }')
        me.run("mud run", has=["today: soup", "isolated but for 1"])
        me.run("mud status", has=["xml", "this machine:"])
        # A colleague's machine, which has not got it.
        me.run(remove)
        me.run("mud run", code=1, has=["xml", "this machine"])
        me.run("mud clean")
        me.run("mud run", code=1, has=["xml", "this machine"])
        me.run("mud remove xml", has=["Removing xml"])
    me.run("mud add tinyxml2", has=["Adding tinyxml2"])
    me.run("mud run", has=["today: soup", "isolated"], lacks=["isolated but"])
    me.run("mud test", has=["no tests"])
    me.ends_the_day(["tinyxml2"], tests=False)
    me.cd("..")


def digest(me):
    """OpenSSL from the machine, in two programs of a workspace, and with a library that needs it."""
    me.run("mud new digest")
    me.cd("digest")
    me.write("src/main.cpp", (me.files / "digest/main.cpp").read_text(encoding="utf-8"))
    me.run("mud add openssl --from-machine", has=["Adding openssl from this machine"])
    me.run("mud run", has=["2cf24dba with OpenSSL", "isolated but for 1"])
    me.run("mud run --release", has=["2cf24dba with OpenSSL"])
    me.run("mud status", has=["openssl", "this machine:"])
    me.run("mud add doctest --dev", has=["Adding doctest"])
    me.write("tests/digest.cpp", "#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n#include <doctest/doctest.h>\n\n"
             '#include <openssl/evp.h>\n\nTEST_CASE("sha256") { CHECK(EVP_MD_get_size(EVP_sha256()) == 32); }\n')
    me.run("mud test", has=["100% tests passed"])
    # curl needs OpenSSL too; on Windows it uses the system's own.
    me.run("mud add curl", has=["Adding curl"])
    me.write("src/main.cpp", (me.files / "digest/with_curl.cpp").read_text(encoding="utf-8"))
    if WINDOWS:
        me.run("mud run", has=["curl Schannel"])
    else:
        me.run("mud run", code=2, has=["`curl` needs `openssl`", "from this machine"])
        if SYSTEM == "linux":
            me.run("sudo apt-get install -y -qq libcurl4-openssl-dev")
        me.run("mud remove curl", has=["Removing curl"])
        me.run("mud add curl --from-machine", has=["Adding curl from this machine"])
        me.run("mud run", has=["curl ", "isolated but for 2"])
    me.run("mud remove curl", has=["Removing curl"])
    me.write("src/main.cpp", (me.files / "digest/main.cpp").read_text(encoding="utf-8"))
    me.ends_the_day(["openssl", "doctest"])
    me.cd("..")

    (me.cwd / "vault").mkdir()
    me.cd("vault")
    me.write("mud.toml", '[workspace]\nmembers = ["hashes", "check"]\n')
    me.run("mud new hashes --lib")
    me.run("mud new check")
    me.write("hashes/src/hashes.cpp", "#include <hashes/hashes.hpp>\n\n#include <openssl/evp.h>\n\nnamespace hashes {\n"
             "int add(int a, int b) { return a + b + EVP_MD_get_size(EVP_sha256()); }\n}  // namespace hashes\n")
    me.write("hashes/tests/add.cpp", "#include <hashes/hashes.hpp>\n\nint main() { return hashes::add(2, 3) == 37 ? 0 : 1; }\n")
    me.write("check/src/main.cpp", '#include <hashes/hashes.hpp>\n\n#include <cstdio>\n\nint main() { std::printf("%d\\n", hashes::add(2, 3)); }\n')
    me.run("mud add openssl --from-machine -p hashes", has=["Adding openssl from this machine"])
    me.run("mud add hashes -p check", has=["Adding hashes"])
    me.run("mud run -p check", has=["37", "isolated but for 1"])
    me.run("mud test", has=["100% tests passed"])
    me.run("mud tree", has=["openssl"])
    me.run("mud status", has=["openssl", "this machine:"])
    me.run("mud install -p check --prefix out", has=["Installing bin/check", "openssl"])
    me.cd("..")


def host(me):
    """What belongs to the system, under another name on each."""
    started(me, "host")
    me.run("mud build", code=range(0, 2))
    more(me, SYSTEM_LIBRARIES)
    me.run("mud run", has=[f"{SYSTEM} answers", "isolated"], lacks=["isolated but"])
    me.run("mud run --release", has=[f"{SYSTEM} answers"])
    me.run("mud status", has=["platform"])
    me.run("mud tree", has=["platform"])
    me.run("mud install --prefix out", has=["Installing bin/host"])
    me.edit("mud.toml", {"windows": '"ws2_32"', "macos": '"IOKit"', "linux": '"crypt"'}[SYSTEM], '"ws2_33"')
    me.run("mud build", code=1, has=["ws2_33"])
    me.edit("mud.toml", '"ws2_33"', {"windows": '"ws2_32"', "macos": '"IOKit"', "linux": '"crypt"'}[SYSTEM])
    me.run("mud build", has=["Finished dev"])
    # An entry for the other systems only.
    me.edit("mud.toml", {"windows": "windows =", "macos": "macos =", "linux": "linux ="}[SYSTEM] + " { libs", "# { libs")
    me.write("src/main.cpp", 'int main() { return 0; }\n')
    me.run("mud build", has=["Finished dev"])
    me.run("mud status", has=["not used here"])
    me.run("mud remove platform", has=["Removing platform"])
    me.run("mud build", has=["Finished dev"])
    me.cd("..")


def answer(me):
    """Python inside a program: a CMake package that the index does not know."""
    if SYSTEM == "linux":
        me.run("sudo apt-get install -y -qq python3-dev")
    started(me, "answer")
    more(me, PYTHON)
    me.run("mud run", has=["python says 42", "isolated but for 1"])
    me.run("mud status", has=["python", "this machine:"])
    me.edit("mud.toml", 'components = ["Development"]', 'components = ["Development"], targets = ["Python3::Pyhton"]')
    me.run("mud build", code=1, has=["has no target `Python3::Pyhton`", "Python3::Python"])
    me.edit("mud.toml", "Pyhton", "Python")
    me.run("mud run", has=["python says 42"])
    me.edit("mud.toml", '"Python3"', '"Pithon3"')
    me.run("mud build", code=1, has=["Pithon3"])
    me.cd("..")


def stamp(me):
    """A `build.cmake` that looks for a program: an ordinary tool, then with the machine opened to it."""
    started(me, "stamp")
    me.write("build.cmake", (me.files / "stamp/build.cmake").read_text(encoding="utf-8"))
    me.run("mud run", has=["built with git version", "isolated"])
    more(me, '\n[cmake]\nvariables-from-machine = ["STAMP_GIT_PROGRAM"]\n')
    me.run("mud run", has=["built with git version"])
    me.edit("mud.toml", 'variables-from-machine = ["STAMP_GIT_PROGRAM"]', 'from-machine = ["*"]')
    me.run("mud run", has=["built with git version", "not isolated" if SYSTEM == "macos" else "no library from this machine"])
    me.run("mud add fmt", has=["Adding fmt"])
    me.run("mud run", has=["Building fmt", "built with git version"])
    me.run("mud status", has=["fmt", "mud store"])
    me.run("mud run --release", has=["built with git version"])
    if SYSTEM != "windows":  # and a library that it finds there
        me.write("build.cmake", (me.cwd / "build.cmake").read_text(encoding="utf-8")
                 + "find_package(ZLIB REQUIRED)\ntarget_link_libraries(bin_stamp PRIVATE ZLIB::ZLIB)\n")
        me.run("mud run", has=["built with git version", "not isolated"])
        me.run("mud status", has=["zlib", "this machine"])
        me.edit("mud.toml", 'from-machine = ["*"]', 'from-machine = []')
        me.run("mud run", code=1, has=["ZLIB", "mud add zlib"])
        me.run("mud add zlib", has=["Adding zlib"])
        me.run("mud run", has=["built with git version", "isolated"], lacks=["not isolated"])
    me.cd("..")
