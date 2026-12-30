"""What a week of use brings on Windows: another version of mud, editors and debuggers, the networks
people sit in, several projects and several people, a store that grows and moves, and a build server.
Played by sessions.py."""

import hashlib
import os
import re
import shutil
import subprocess
import time
import traceback
from pathlib import Path

from network import Authority, Proxy, no_servers
from playing import (
    FMT_MAIN, RAW, REPO, SERVER, SHARED, Session, another_drive, home, install, new_window, studio)

OLD = "0.1.0"
OLD_ARCHIVE = f"https://github.com/flicksell/mudskipper/releases/download/v{OLD}"
OLD_SCRIPT = f"https://raw.githubusercontent.com/flicksell/mudskipper/v{OLD}/install.ps1"
TEAM = Path("C:/team")  # what several people of one machine work in


def chapters(report, *parts):
    """Each of `parts`, also when one before it stopped."""
    for part in parts:
        try:
            part(report)
        except Exception:  # the others are still worth reading
            report.problems.append(f"{part.__name__} stopped:\n{traceback.format_exc()}")


def edit(s, name, old, new):
    text = (s.cwd / name).read_text(encoding="utf-8")
    if old not in text:
        s.problem(f"edit {name}", f"holds no {old!r}")
    s.write(name, text.replace(old, new))


def commit(s, message):
    s.run(f"git add --all; git commit -q -m '{message}'")


def git_user(s):
    s.run("git config --global user.name Ada; git config --global user.email ada@example.com; "
          "git config --global init.defaultBranch main")


# ---------------------------------------------------------------- another version of mud


NOTES_HPP = """#pragma once
#include <string>

std::string note(const std::string& text);
"""
NOTES_CPP = """#include <notes/note.hpp>

#include <fmt/format.h>
#include <sqlite3.h>

std::string note(const std::string& text) { return fmt::format("{} (sqlite {})", text, sqlite3_libversion()); }
"""
NOTES_MAIN = """#include <cstdio>
#include <notes/note.hpp>

int main(int argc, char** argv) { std::puts(note(argc > 1 ? argv[1] : "a note").c_str()); }
"""
NOTES_TEST = """#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <notes/note.hpp>

TEST_CASE("the text is in the note") { CHECK(note("milk").find("milk") == 0); }
"""
PACKED_CMAKE = """cmake_minimum_required(VERSION 3.20)
project(packed CXX)

find_package(ZLIB REQUIRED)
add_executable(packed main.cpp)
target_link_libraries(packed PRIVATE ZLIB::ZLIB)
enable_testing()
add_test(NAME runs COMMAND packed)
"""
PACKED_MAIN = """#include <cstdio>
#include <zlib.h>

int main() { std::printf("packed with zlib %s\\n", zlibVersion()); }
"""


def make_notes(s):
    s.run("mud new notes")
    s.cd("notes")
    s.run("mud add fmt@11.2.0")
    s.run("mud add sqlite3")
    s.run("mud add doctest --dev")
    s.write("include/notes/note.hpp", NOTES_HPP)
    s.write("src/note.cpp", NOTES_CPP)
    s.write("src/main.cpp", NOTES_MAIN)
    s.write("tests/note.cpp", NOTES_TEST)
    s.run("mud run -- milk", has=["milk (sqlite"])
    s.run("mud test", has=["100% tests passed"])
    s.run("mud build --release")
    s.run("git init -q")
    commit(s, "First")


def make_packed(s):
    s.cd("packed")
    s.cwd.mkdir()
    s.write("CMakeLists.txt", PACKED_CMAKE)
    s.write("main.cpp", PACKED_MAIN)
    s.write(".gitignore", ".mud/\ncompile_commands.json\n")
    s.run("mud build", code=1, has=["mud add zlib"])
    s.run("mud add zlib")
    s.run("mud run", has=["packed with zlib"])
    s.run("git init -q")
    commit(s, "First")


def a_day(s, said):
    """What is typed in a project that was built before."""
    s.run("mud build")
    s.run("mud run", has=[said])
    s.run("mud build", lacks=["Building", "Configuring"])
    s.run("mud test", has=["100% tests passed"])
    s.run("mud build --release")
    s.run("mud build --release", lacks=["Building", "Configuring"])
    s.run("mud status", lacks=["not built"])
    s.run("mud tree")
    s.run("git status --short; git --no-pager diff --stat")


def upgrade(report):
    work = home() / "work"
    s = Session(report, "100 the first version", "PowerShell", work, MUD_DOWNLOAD_URL=OLD_ARCHIVE)
    s.older = True
    git_user(s)
    shown = s.run(f"irm {OLD_SCRIPT} | iex", has=[f"installed mud {OLD}"])
    told = re.search(r"^ +(\[Environment\]::SetEnvironmentVariable.*)$", shown.text, re.M)
    s.run(told[1])
    s.env = new_window()
    s.run("mud --version", has=[f"mud {OLD}"])
    make_notes(s)
    s.cd("..")
    make_packed(s)

    def upgrading(report):
        s = Session(report, "101 the upgrade", "PowerShell", work)
        s.older = True
        s.run("mud new server")
        s.cd("server")
        s.write("src/main.cpp", '#include <chrono>\n#include <iostream>\n#include <thread>\n\nint main() {\n'
                '  std::cout << "serving" << std::endl;\n  std::this_thread::sleep_for(std::chrono::seconds(40));\n}\n')
        s.run("mud build")
        s.note("a program still runs from `mud run` in another window")
        served = s.begin("mud run")
        time.sleep(8)
        s.env["MUD_DOWNLOAD_URL"] = SERVER
        s.run(f"irm {SERVER}/install.ps1 | iex", code="any")
        s.run("mud --version")
        s.end("mud run", served, has=["serving"])
        s.older = False
        s.note("it has ended")
        s.run(f"irm {SERVER}/install.ps1 | iex", has=["installed mud"])
        s.run("Get-ChildItem -Name $env:USERPROFILE\\.local\\bin")
        s.run("mud --version", lacks=[f"mud {OLD} "])

    def working_on(report):
        s = Session(report, "102 a day with the new version", "PowerShell", work / "notes")
        s.run("mud doctor")
        s.run("mud status")
        s.run("mud test", has=["100% tests passed"])
        a_day(s, "a note (sqlite")
        s.run("mud update")
        s.run("mud build")
        s.run("mud add zlib")
        edit(s, "src/note.cpp", "#include <sqlite3.h>", "#include <sqlite3.h>\n#include <zlib.h>")
        s.run("mud run", has=["a note"])
        s.run("mud remove zlib")
        s.run("mud build", code=1, has=["mud add zlib"])
        s.run("git checkout -q src; mud build")
        s.run("mud update fmt@12.2.1")
        s.run("mud test", has=["100% tests passed"])
        s.run("git --no-pager diff mud.toml")
        s.run("mud clean")
        s.run("mud run", has=["a note"], lacks=["Building fmt", "Building sqlite3"])
        commit(s, "With the new version")
        s = Session(report, "103 the CMake project with the new version", "PowerShell", work / "packed")
        a_day(s, "packed with zlib")
        s.run("mud update")
        s.run("mud remove zlib")
        s.run("mud build", code=1, has=["mud add zlib"])
        s.run("mud add zlib")
        s.run("mud run", has=["packed with zlib"])
        s.run("git status --short; git --no-pager diff")

    def colleague_with_the_old_one(report):
        s = Session(report, "104 a colleague with the first version", "PowerShell", home() / "colleague",
                    MUD_DOWNLOAD_URL=OLD_ARCHIVE, MUD_INSTALL_DIR=str(home() / "old-mud"))
        s.older = True
        s.run(f"irm {OLD_SCRIPT} | iex", has=[f"installed mud {OLD}"])
        old_path = f"{home() / 'old-mud'};{s.env['PATH']}"
        s.env = {**new_window(), "PATH": old_path, "MUD_HOME": str(home() / "home-colleague")}
        s.run("mud --version", has=[f"mud {OLD}"])
        s.run(f"git clone -q '{work}\\notes'; git clone -q '{work}\\packed'")
        s.cd("notes")
        a_day(s, "a note (sqlite")
        s.run("mud add zlib")
        s.run("mud build")
        s.run("mud doctor")
        s.run("mud update")
        s.run("mud build")
        s.run("git --no-pager diff --stat")
        commit(s, "Of the colleague")
        s.cd("../packed")
        a_day(s, "packed with zlib")
        s.note("back at the first machine, with the new version")
        s = Session(report, "105 what the colleague changed", "PowerShell", work / "notes")
        s.run(f"git pull -q '{home()}\\colleague\\notes' HEAD")
        a_day(s, "a note (sqlite")
        s.note("something only the new version has: fmt as a DLL")
        edit(s, "mud.toml", 'fmt = "', 'fmt = { options = { BUILD_SHARED_LIBS = true }, version = "')
        text = (s.cwd / "mud.toml").read_text(encoding="utf-8")
        s.write("mud.toml", re.sub(r'(BUILD_SHARED_LIBS.*version = "[^"]*")', r"\1 }", text))
        s.run("mud run", has=["a note"])
        commit(s, "fmt as a DLL")
        s = Session(report, "106 the colleague gets it", "PowerShell", home() / "colleague" / "notes",
                    MUD_HOME=str(home() / "home-colleague"))
        s.older = True
        s.env["PATH"] = old_path
        s.run(f"git pull -q '{work}\\notes' HEAD")
        s.run("mud run", code="any")
        s.run("mud test", code="any")

    def both_in_one_folder(report):
        s = Session(report, "107 both versions in one project", "PowerShell", work / "packed")
        new_path = s.env["PATH"]
        for turn in range(2):
            s.note(f"the first version, for the {turn + 1}. time")
            s.env["PATH"] = f"{home() / 'old-mud'};{new_path}"
            s.older = True
            s.run("mud run", has=["packed with zlib"])
            s.run("mud test", has=["100% tests passed"])
            s.run("mud run", has=["packed with zlib"], lacks=["Building", "Configuring"])
            s.note("the new one")
            s.env["PATH"] = new_path
            s.older = False
            s.run("mud run", has=["packed with zlib"])
            s.run("mud run", has=["packed with zlib"], lacks=["Building", "Configuring"])
            s.run("mud status")
        s.run("Get-ChildItem -Force -Name")
        s.run("git status --short")
        s.run("Get-ChildItem $env:LOCALAPPDATA\\mud\\store -Name")
        s.run("mud doctor")

    chapters(report, upgrading, working_on, colleague_with_the_old_one, both_in_one_folder)


# ---------------------------------------------------------------- editors and debuggers


def tool(name):
    """A program of Visual Studio's Clang, else of the LLVM of this machine."""
    for folder in (Path(studio(), "VC/Tools/Llvm/x64/bin"), Path("C:/Program Files/LLVM/bin")):
        if (folder / name).exists():
            return str(folder / name).replace("/", "\\")
    return None


def editors(report):
    install(report)
    clangd = tool("clangd.exe")
    cdb = next(iter(Path("C:/Program Files (x86)/Windows Kits/10/Debuggers/x64").glob("cdb.exe")), None)

    def code(report):
        s = Session(report, "110 Visual Studio Code", "PowerShell", home() / "code")
        s.note(f"clangd: {clangd}")
        git_user(s)
        s.run("mud help --all | Select-String -Context 0,1 'compile_commands|editor|clangd|IntelliSense'")
        check = f"& '{clangd}' --check={{}} 2>&1 | Select-String 'error:|errors|Failed|compile command|^E\\['"
        s.run("mud new viewer")
        s.cd("viewer")
        s.note("opened in the editor before the first build")
        s.run(check.format("src/main.cpp"), code="any")
        s.run("mud build")
        s.run("Get-Content compile_commands.json")
        s.run(check.format("src/main.cpp"), code="any", has=["0 errors"])
        s.note("a library is added, and the editor is still open")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run(check.format("src/main.cpp"), code="any")
        s.run("mud build")
        s.run(check.format("src/main.cpp"), code="any", has=["0 errors"])
        s.note("a new file, before a build and after it")
        s.write("include/viewer/page.hpp", "#pragma once\nint page();\n")
        s.write("src/page.cpp", "#include <fmt/format.h>\n#include <viewer/page.hpp>\n\nint page() { return FMT_VERSION; }\n")
        s.write("tests/page.cpp", "#include <viewer/page.hpp>\n\nint main() { return page() > 0 ? 0 : 1; }\n")
        s.run(check.format("src/page.cpp"), code="any")
        s.run("mud build")
        s.run(check.format("src/page.cpp"), code="any", has=["0 errors"])
        s.run(check.format("tests/page.cpp"), code="any", has=["0 errors"])
        s.run(check.format("include/viewer/page.hpp"), code="any", has=["0 errors"])
        profile = "Select-String -AllMatches -Pattern '-MDd?|-DNDEBUG|build\\\\\\\\(dev|release)' compile_commands.json | " \
                  "ForEach-Object { $_.Matches.Value } | Sort-Object -Unique"
        s.note("from dev to release and back: which of the two does the editor see?")
        s.run(profile)
        s.run("mud build --release")
        s.run(profile)
        s.run(check.format("src/main.cpp"), code="any", has=["0 errors"])
        s.run("mud build")
        s.run(profile)
        s.run(check.format("src/main.cpp"), code="any", has=["0 errors"])
        s.run("mud test --release; " + profile)
        s.run("mud run; " + profile)
        s.note("a clone whose first build does not compile: the editor is needed most now")
        s.run("git init -q")
        commit(s, "First")
        s.cd("..")
        s.run("git clone -q viewer clone")
        s.cd("clone")
        s.write("src/main.cpp", "#include <fmt/format.h>\nint main() { return missing; }\n")
        s.run("mud build", code=1, has=["missing"])
        s.run("Get-ChildItem -Name")
        s.run(check.format("src/main.cpp"), code="any", has=["undeclared"], lacks=["file not found"])
        s.note("mud clean, with the editor open")
        s.run("mud clean; Get-ChildItem -Force -Name")
        s.note("what the editor does with the file: one command of it, in a plain window and in Visual Studio's")
        s.cd("../viewer")
        s.run("$one = (Get-Content -Raw compile_commands.json | ConvertFrom-Json)[0]; Set-Location $one.directory; "
              "cmd /c $one.command; exit $LASTEXITCODE", code="any")

    def studios(report):
        s = Session(report, "111 Visual Studio and CLion", "PowerShell", home() / "studio")
        s.note("docs/new-project.md, `Editor setup`: " +
               (REPO / "docs/new-project.md").read_text(encoding="utf-8").split("## Editor setup")[1].split("##")[0])
        s.run("mud new opened")
        s.cd("opened")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud build")
        s.note("Visual Studio opens a folder with a CMakeLists.txt; the one here is mud's own, in .mud/gen")
        s.shell = "Developer Command Prompt"
        s.run("cmake -S . -B out\\build\\x64-Debug -G Ninja", code=None)
        s.run("cmake -S .mud\\gen -B ..\\out -G Ninja", code="any")
        s.run("mud build", lacks=["error:"])
        s.shell = "PowerShell"
        s.run("mud status")
        s.note("an existing CMake project with zlib from mud, opened there: what Visual Studio and CLion run is CMake alone")
        s.cwd = home() / "studio" / "packed"
        s.write("CMakeLists.txt", PACKED_CMAKE)
        s.write("main.cpp", PACKED_MAIN)
        s.run("mud add zlib")
        s.run("mud run", has=["packed with zlib"])
        s.run("Get-ChildItem -Name")
        s.run(f"& '{clangd}' --check=main.cpp 2>&1 | Select-String 'errors|error:'", code="any", has=["0 errors"])
        s.shell = "Developer Command Prompt"
        s.run("cmake -S . -B out\\build\\x64-Debug -G Ninja", code="any")
        s.shell = "PowerShell"
        s.run("mud build", lacks=["error:"])
        s.run("mud help existing-cmake | Select-String 'Visual Studio|CLion|IDE|editor'", code="any")

    def debuggers(report):
        s = Session(report, "112 debuggers", "PowerShell", home() / "debug")
        s.note(f"cdb: {cdb}")
        s.run("mud new traced")
        s.cd("traced")
        s.run("mud add fmt zlib")
        s.write("src/parts.hpp", "#pragma once\nint total(int count);\n")
        s.write("src/parts.cpp", '#include "parts.hpp"\n#include <zlib.h>\n\nint total(int count) {\n  int sum = 0;\n'
                "  for (int i = 0; i < count; ++i) {\n    sum += i;\n  }\n"
                '  sum += static_cast<int>(crc32(0, reinterpret_cast<const Bytef*>("a"), 1) % 7);\n  return sum;\n}\n')
        s.write("src/main.cpp", '#include <fmt/core.h>\n#include "parts.hpp"\n\nint main() {\n  int answer = total(9);\n'
                '  fmt::print("total {}\\n", answer);\n  return 0;\n}\n')
        s.run("mud build")
        s.run("Get-ChildItem -Name .mud\\build\\dev\\bin")
        program = ".mud\\build\\dev\\bin\\traced.exe"

        def debug(program, steps="g; kn; p; dv; g; kn", **expected):
            if cdb:
                s.run(f"& '{cdb}' -lines -c 'l+*; bm traced!total; bm traced!crc32; {steps}; q' {program}",
                      code="any", timeout=120, **expected)

        debug(program, has=["parts.cpp", "count = 0n9"], lacks=["crc32.c "])
        s.note("a user steps into a library and sees no source: is it said why, and what to do?")
        s.run("mud help --all | Select-String -Context 0,2 'debug'")
        s.run("mud build --help")
        s.run("Add-Content mud.toml \"`n[build]`ndebug-dependencies = true\"; mud build")
        debug(program, has=["parts.cpp", "crc32.c "])
        s.run("mud run", has=["total"])
        s.note("a release build in the debugger")
        s.run("mud build --release")
        s.run("Get-ChildItem -Name .mud\\build\\release\\bin")
        debug(".mud\\build\\release\\bin\\traced.exe", "g")  # which has no symbols to stop at
        s.note("the program is held in the debugger while it is built again")
        if cdb:
            held = subprocess.Popen([str(cdb), str(s.cwd / program)], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL)
            time.sleep(5)
            edit(s, "src/main.cpp", "total {}", "the total {}")
            s.run("mud build", code=1, has=["is in use"])
            held.communicate(b"q\n", timeout=30)
            s.run("mud run", has=["the total"])

    chapters(report, code, studios, debuggers)


# ---------------------------------------------------------------- networks


def proxies(report):
    install(report)
    work = home() / "networks"
    proxy = Proxy()
    authority = Authority(SHARED / "authority", "C:/Program Files/Git/usr/bin/openssl.exe")

    def used(s):
        for line in proxy.take_asked():
            s.say(f"  the proxy: {line}")

    def session(name, shell="PowerShell", **variables):
        folder = work / name.split()[0]
        s = Session(report, name, shell, folder, MUD_HOME=str(folder / "home"), **variables)
        return s

    def first(s, name, code=0, **expected):
        """A project with a library, on a machine that has nothing yet."""
        s.run(f"mud new {name}")
        s.cd(name)
        s.run("mud add fmt")
        used(s)
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", code=code, **expected)
        used(s)

    def behind_a_proxy(report):
        s = session("120 a company's proxy")
        settings = "HKCU:\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings"
        with no_servers():
            s.note("Windows knows the proxy, as the company has set it up; nothing leaves the machine but through it")
            s.run(f"Set-ItemProperty '{settings}' ProxyEnable 1; Set-ItemProperty '{settings}' ProxyServer "
                  f"'127.0.0.1:{proxy.port}'; Set-ItemProperty '{settings}' ProxyOverride '<local>;127.0.0.1'")
            other = str(s.cwd / "bin")
            s.env.update(MUD_DOWNLOAD_URL=OLD_ARCHIVE, MUD_INSTALL_DIR=other)
            s.run(f"irm {RAW}/install.ps1 | iex", code="any")
            used(s)
            s.shell = "PowerShell 7"
            s.run(f"irm {RAW}/install.ps1 | iex", code="any")
            used(s)
            s.shell = "PowerShell"
            del s.env["MUD_DOWNLOAD_URL"], s.env["MUD_INSTALL_DIR"]
            s.run("mud doctor", has=["HTTPS_PROXY", "Could not resolve host"])
            first(s, "hello", code=1, has=["HTTPS_PROXY"])
            s.note("as the message says: HTTPS_PROXY")
            s.env["HTTPS_PROXY"] = proxy.url
            s.run("mud doctor", has=["github.com answers"])
            used(s)
            s.run("mud run", has=["hello from fmt"])
            used(s)
            s.run("mud add zlib")
            s.run("mud update")
            s.run("mud build --release")
            s.run("mud test", code="any")
            s.run("mud index update")
            used(s)
            s.note("the same without `http://`, in cmd.exe, and only git's own setting")
            s.shell = "cmd.exe"
            s.env["HTTPS_PROXY"] = f"127.0.0.1:{proxy.port}"
            s.run("mud update")
            s.run("mud doctor", has=["github.com answers"])
            del s.env["HTTPS_PROXY"]
            s.run(f"git config --global http.proxy {proxy.url}")
            s.run("mud update")
            s.run("mud doctor")
            s.run(f"set MUD_HOME={s.cwd.parent}\\home-2&& mud build", code="any")
            s.run("git config --global --unset http.proxy")
            used(s)
            s.note("a proxy that wants a name and a password")
            proxy.password = "ada:pass%word"
            s.env["HTTPS_PROXY"] = proxy.url
            s.env["MUD_HOME"] = str(s.cwd.parent / "home-3")
            s.run("mud doctor", has=["<name>:<password>"])
            s.run("mud update")
            s.run("mud build", code=1, has=["<name>:<password>"])
            s.env["HTTPS_PROXY"] = proxy.url.replace("//", "//ada:pass%25word@")
            s.run("mud doctor", has=["github.com answers"])
            s.run("mud run", has=["hello from fmt"], lacks=["pass%25word"])
            used(s)
            proxy.password = None
            s.shell = "PowerShell"
            s.run(f"Set-ItemProperty '{settings}' ProxyEnable 0")

    def replaced_certificates(report):
        s = session("121 a proxy that replaces certificates", HTTPS_PROXY=proxy.url)
        proxy.authority = authority
        s.run("git config --show-origin --get-all http.sslBackend", code="any")
        with no_servers():
            s.note("the machine does not know the company's authority yet")
            s.run("mud doctor", has=["install the company's authority"])
            first(s, "hello", code=1, has=["install the company's authority"])
            s.note("the company puts it into the machine's store, where the browser finds it")
            subprocess.run(["certutil", "-addstore", "-f", "Root", str(authority.certificate)], check=True,
                           stdout=subprocess.DEVNULL)
            s.run("mud doctor", has=["github.com answers"])
            s.run("mud update", lacks=["warning"])
            s.run("mud run", has=["hello from fmt"])
            used(s)
            s.note("git with certificates of its own, as Git for Windows can be installed")
            s.run("git config --global http.sslBackend openssl")
            s.run("mud add zlib")
            s.run("mud build", code=1, has=["git config --global http.sslBackend schannel"])
            s.run("git config --global http.sslBackend schannel")
            s.run("mud run", has=["hello from fmt"])
            used(s)
            s.run("git config --global --unset http.sslBackend")
        proxy.authority = None

    def answers_too_many(report):
        proxy.authority = authority
        subprocess.run(["certutil", "-addstore", "-f", "Root", str(authority.certificate)], check=True,
                       stdout=subprocess.DEVNULL)
        for number, status in (("122", "403 Forbidden"), ("123", "429 Too Many Requests")):
            s = session(f"{number} GitHub answers {status}", HTTPS_PROXY=proxy.url)
            # So that the answer is seen, whatever each program thinks of the certificate.
            s.run("git config --global http.sslBackend schannel; git config --global http.schannelCheckRevoke false; "
                  "Set-Content $env:USERPROFILE\\_curlrc 'ssl-no-revoke'")
            proxy.answer = status
            s.run("mud doctor")
            first(s, "hello", code=1, has=["wait some minutes"])
            s.run("mud index update", code="any")
            proxy.answer = None
            s.note("GitHub answers again")
            s.run("mud run", has=["hello from fmt"])
            proxy.answer = status
            s.note("and not again")
            s.run("mud run", has=["hello from fmt"])
            s.run("mud add zlib")
            s.run("mud build", code=1, has=["wait some minutes"])
            s.run("mud update")
            s.run("mud add tinymath --git https://github.com/flicksell/tinymath --tag v1", code="any")
            s.run("mud add tinymath --url https://github.com/flicksell/tinymath/archive/v1.tar.gz", code="any")
            used(s)
            proxy.answer = None
        s.run("git config --global --unset http.sslBackend; git config --global --unset http.schannelCheckRevoke; "
              "Remove-Item $env:USERPROFILE\\_curlrc")
        proxy.authority = None

    def without_a_network(report):
        s = session("124 no network after a first build")
        s.run("mud new other")
        s.cd("other")
        s.run("mud add zlib")
        s.write("src/main.cpp", PACKED_MAIN)
        s.run("mud run", has=["packed with zlib"])
        s.cd("..")
        first(s, "hello")
        existing = s.cwd.parent / "fetched"
        shutil.copytree(REPO / "tests/first_hour/fixtures/fetched", existing)
        s.cwd = existing
        s.run("mud run", has=["fetched with"])
        s.cd("../hello")
        with no_servers():
            s.note("the train enters the tunnel")
            s.write("tests/adds.cpp", "int main() { return 0; }\n")
            s.run("mud build")
            s.run("mud run", has=["hello from fmt"])
            s.run("mud test", has=["100% tests passed"])
            s.run("mud build --release")
            s.run("mud status")
            s.run("mud tree")
            s.run("mud search json")
            s.run("mud info fmt")
            s.run("mud doctor")
            s.note("a library that another project uses, one that none does, and the same as a line of mud.toml")
            s.run("mud add zlib")
            s.run("mud build")
            s.run("mud add sqlite3")
            s.run("mud build", code=1)
            s.run("mud run", code=1)
            s.run("mud remove sqlite3")
            s.run("mud run", has=["hello from fmt"])
            s.run("mud add nothing-like-this", code=2)
            s.run("mud add tinymath --git https://github.com/flicksell/tinymath --tag v1", code="any")
            s.run("mud update")
            s.run("mud update fmt")
            s.run("mud update fmt@11.2.0", code="any")
            s.run("mud build", code="any")
            s.run("mud update fmt@12.2.1", code="any")
            s.run("mud run", has=["hello from fmt"])
            s.run("mud index update", code="any")
            s.run("mud clean")
            s.run("mud run", has=["hello from fmt"])
            s.note("a new project, from nothing")
            s.cd("..")
            s.run("mud new tunnel")
            s.cd("tunnel")
            s.run("mud run", has=["Hello from tunnel!"])
            s.run("mud add fmt")
            s.write("src/main.cpp", FMT_MAIN)
            s.run("mud run", has=["hello from fmt"])
            s.note("the project that declares fmt with FetchContent")
            s.cwd = existing
            s.run("mud run", has=["fetched with"])
            s.run("mud clean")
            s.run("mud run", has=["fetched with"])
            s.run("mud build --release")
            s.note("a colleague's clone of a project with other pins")
            s.cd("../hello")
            s.run("git init -q; git add --all; git -c user.name=a -c user.email=a@b commit -q -m First; "
                  "git clone -q . ../hello-clone")
            s.cd("../hello-clone")
            s.run("mud run", has=["hello from fmt"])
        s.note("the network is back")
        s.run("mud add sqlite3")
        s.run("mud run", has=["hello from fmt"])

    def broken_off(report):
        s = session("125 the network drops", HTTPS_PROXY=proxy.url)
        s.run("mud new dropped")
        s.cd("dropped")
        proxy.cut = 9000
        s.note("while the index is fetched")
        s.run("mud add fmt")
        used(s)
        s.write("src/main.cpp", FMT_MAIN)
        proxy.cut = 200_000
        s.note("while Ninja or CMake is downloaded")
        s.run("mud build", code=1)
        used(s)
        proxy.cut = None
        s.run("mud run", has=["hello from fmt"])
        s.note("while the source of a library is fetched")
        s.run("mud add spdlog sqlite3")
        proxy.cut = 60_000
        for _ in range(2):
            s.run("mud build", code=1, has=["the connection broke off"])
            used(s)
        s.note("the server sends nothing more, and the line stays open")
        proxy.cut, proxy.stall = None, 60_000
        s.run("mud build", code=1, has=["the connection broke off"])
        used(s)
        proxy.stall = None
        s.run("mud run", has=["hello from fmt"])
        s.run("mud doctor")

    chapters(report, behind_a_proxy, replaced_certificates, answers_too_many, without_a_network, broken_off)


# ---------------------------------------------------------------- several projects, several people


def several(report):
    install(report)
    work = home() / "several"

    def workspace(report):
        s = Session(report, "130 a workspace", "PowerShell", work / "game")
        git_user(s)
        s.run("mud new engine --lib")
        s.run("mud new game")
        s.run("mud new editor")
        s.write("mud.toml", '[workspace]\nmembers = ["engine", "game", "editor"]\n')
        s.run("mud build")
        s.run("mud add engine", code="any")
        s.run("mud add engine -p game")
        s.run("mud add engine -p editor")
        s.run("mud add fmt -p engine")
        s.run("mud add doctest --dev -p engine")
        s.cd("editor")
        s.run("mud add nlohmann-json")
        s.cd("..")
        s.run("Get-Content game/mud.toml, editor/mud.toml, engine/mud.toml")
        s.run("Get-ChildItem engine -Recurse -Name")
        s.write("engine/include/engine/say.hpp", "#pragma once\n#include <string>\n\nstd::string say(int number);\n")
        s.write("engine/src/say.cpp", '#include <engine/say.hpp>\n#include <fmt/format.h>\n\n'
                'std::string say(int number) { return fmt::format("engine says {}", number); }\n')
        s.write("engine/tests/say.cpp", "#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n#include <doctest/doctest.h>\n"
                '#include <engine/say.hpp>\n\nTEST_CASE("says") { CHECK(say(1) == "engine says 1"); }\n')
        s.write("game/src/main.cpp", "#include <cstdio>\n#include <engine/say.hpp>\n\nint main() { std::puts(say(7).c_str()); }\n")
        s.write("editor/src/main.cpp", "#include <cstdio>\n#include <engine/say.hpp>\n#include <nlohmann/json.hpp>\n\n"
                'int main() { std::puts(nlohmann::json{{"said", say(8)}}.dump().c_str()); }\n')
        s.run("mud build")
        s.run("mud test", has=["100% tests passed"])
        s.run("mud run", code="any")
        s.run("mud run -p game", has=["engine says 7"])
        s.run("mud run --bin editor", code="any")
        s.run("mud -C editor run", has=["engine says 8"])
        s.note("the library is changed: who builds, and what")
        edit(s, "engine/src/say.cpp", "engine says", "the engine says")
        s.cd("game")
        s.run("mud run", has=["the engine says 7"])
        s.run("mud test", code="any")
        s.cd("../engine")
        s.run("mud test", code=1, has=["the engine says 1"])
        s.cd("..")
        edit(s, "engine/tests/say.cpp", "engine says", "the engine says")
        s.run("mud test --release", has=["100% tests passed"])
        s.run("mud status")
        s.run("mud tree")
        s.run("mud tree --why fmt")
        s.run("mud status -p editor", code="any")
        s.note("a member is taken out, renamed, and one is forgotten")
        s.run("Rename-Item editor tools; mud build", code="any")
        s.write("mud.toml", '[workspace]\nmembers = ["engine", "game", "tools"]\n')
        s.run("mud run -p editor", has=["the engine says 8"])
        s.run("mud new server")
        s.cd("server")
        s.run("mud add engine", code=2, has=["add `server` to `members`"])
        s.run("mud add fmt")
        s.run("mud run", code="any")
        s.cd("..")
        s.write("mud.toml", '[workspace]\nmembers = ["engine", "game", "tools", "server"]\n')
        s.run("mud build", code="any")
        s.run("mud run -p server", code="any")
        s.run("mud remove fmt -p server")
        s.run("mud update")
        s.run("git init -q; git add --all; git status --short")
        s.run("mud clean; mud test", has=["100% tests passed"])

    def own_repository(report):
        s = Session(report, "131 a library in a repository of its own", "PowerShell", work / "own")
        s.run("mud new units --lib")
        s.cd("units")
        s.run("mud add fmt")
        s.run("mud test", has=["100% tests passed"])
        s.run("git init -q")
        commit(s, "First")
        s.run("git tag v0.1.0")
        s.run(f"git init -q --bare {SHARED}\\units.git; git remote add origin {SHARED}\\units.git; git push -q origin main v0.1.0")
        header = (s.cwd / "include/units/units.hpp").read_text(encoding="utf-8")
        s.note(header)
        s.cd("..")
        s.run("mud new shop")
        s.cd("shop")
        s.write("src/main.cpp", '#include <cstdio>\n#include <units/units.hpp>\n\nint main() { std::printf("sum %d\\n", units::add(2, 3)); }\n')
        s.run(f"mud add units --git {SHARED}\\units.git", code="any")
        s.run("Get-Content mud.toml")
        s.run("mud run", code="any", has=["sum 5"])
        if "units" not in (s.cwd / "mud.toml").read_text(encoding="utf-8"):
            s.run("mud add units --git file:///C:/first-hour/units.git")
            s.run("mud run", has=["sum 5"])
        s.run("mud status")
        s.run("mud tree")

        def change(text, tag=None):
            library = Session(report, "131 a library in a repository of its own", "PowerShell", work / "own/units")
            source = library.cwd / "src/units.cpp"
            source.write_text(re.sub(r"return [^;]*;", f"return {text};", source.read_text(encoding="utf-8")), encoding="utf-8")
            library.run("git commit -q -a -m Change; git push -q origin main" + (f"; git tag {tag}; git push -q origin {tag}" if tag else ""))

        change("10 * (a + b)")
        s.note("the library has changed in its repository")
        s.run("mud run", has=["sum 5"])
        s.run("mud update units")
        s.run("mud run", has=["sum 50"])
        s.run("git init -q")
        commit(s, "First")
        change("100 * (a + b)", "v0.2.0")
        s.run("mud update")
        s.run("mud run", has=["sum 500"])
        s.note("from the branch to a tag, and to the next tag")
        s.run("mud add units --git file:///C:/first-hour/units.git --tag v0.1.0", code="any")
        s.run("mud remove units")
        s.run("mud add units --git file:///C:/first-hour/units.git --tag v0.1.0")
        s.run("mud run", has=["sum 5"])
        s.run("mud update units", code="any")
        s.run("mud update units@v0.2.0", code=2, has=["change its `tag`"])
        s.run("mud update units@0.2.0", code=2, has=["change its `tag`"])
        s.run("mud run", code="any")
        edit(s, "mud.toml", "v0.1.0", "v0.2.0")
        s.run("mud run", has=["sum 500"])
        s.note("both are changed at once: the library from the folder beside this one, and back")
        s.run("mud add units --path ../units", code="any")
        s.run("mud remove units; mud add units --path ../units")
        source = work / "own/units/src/units.cpp"
        source.write_text(re.sub(r"return [^;]*;", "return 7;", source.read_text(encoding="utf-8")), encoding="utf-8")
        s.run("mud run", has=["sum 7"])
        s.run("git checkout -q mud.toml mud.lock; mud run", has=["sum 50"])
        s.note("the repository is moved away")
        (SHARED / "units.git").rename(SHARED / "units-moved.git")
        s.run("mud run", has=["sum 50"])
        s.run("mud update", code="any")
        s.run("mud update units", code="any")

    def places(report):
        """A share of the network, and a drive made with subst."""
        share = "\\\\localhost\\c$" + str(work / "share")[2:]
        s = Session(report, "132 a share of the network", "PowerShell", share)
        s.run("mud new hello")
        s.cd("hello")
        advice = ["`net use S: \\\\localhost\\c$`", "pushd"]
        s.run("mud run", code=1, has=advice, lacks=["CMake Error"])
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.write("tests/adds.cpp", "int main() { return 0; }\n")
        s.run("mud test", code=1, has=advice)
        s.run("mud status", code="any")
        s.run("mud clean")
        s.note("from cmd.exe, which has no such current folder")
        t = Session(report, "132 a share of the network", "cmd.exe", home())
        t.run(f"mud -C {share}\\hello run", code=1, has=advice)
        t.run(f"pushd {share}\\hello && mud run", has=["hello from fmt"])
        t.run(f"net use S: {share[:14]} >nul && S: && cd {str(work / 'share')[2:]}\\hello && mud run", has=["hello from fmt"])
        s.note("MUD_HOME on the share")
        s.env["MUD_HOME"] = share + "\\home"
        s.run("mud doctor", code=1, has=["is on a network share"])
        t.env["MUD_HOME"] = share + "\\home"
        t.run("mud new elsewhere")
        t.cd("elsewhere")
        t.run("mud run", code=1, has=["is on a network share"])
        t.env["MUD_HOME"] = "S:" + str(work / "share")[2:] + "\\home"
        t.run("mud run", has=["Hello from elsewhere!"], slow=400)  # CMake's files, over the network
        t.run("mud add zlib")
        t.run("mud build")

        s = Session(report, "133 a drive of subst", "PowerShell", work / "deep" / "folder with a name")
        s.run(f"subst W: '{s.cwd}'")
        s.cwd = Path("W:/")
        s.run("mud new hello")
        s.run("mud init", code="any")
        s.run("mud init --name root-of-a-drive")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s.run("mud test", code="any")
        s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
        s.env["MUD_HOME"] = "W:\\mud-home"
        s.run("mud run", has=["hello from fmt"])
        s.run("mud doctor")
        s.run("mud clean")
        s.run("Get-ChildItem -Force -Name")
        s.run("subst W: /D", code="any")

    def for_the_team(report):
        """What `colleague` finds: a project and a store of this user."""
        TEAM.mkdir()
        s = Session(report, "134 a project for two people", "PowerShell", TEAM, MUD_HOME="C:\\team\\mud-home")
        s.run("mud new shared")
        s.cd("shared")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s.run("git init -q")
        commit(s, "First")
        s.cd("..")
        del s.env["MUD_HOME"]
        s.run("mud new separate")
        s.cd("separate")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])

    chapters(report, workspace, own_repository, places, for_the_team)


def colleague(report):
    """As another user of the machine, who is no administrator."""
    install(report)
    s = Session(report, "135 the colleague, with the same MUD_HOME", "PowerShell", TEAM / "shared", MUD_HOME="C:\\team\\mud-home")
    s.run("mud doctor", code="any")
    s.run("mud status", code="any")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("mud add zlib")
    s.run("mud build")
    s.run("mud test")
    s.run("mud clean")
    s.run("mud run", has=["hello from fmt"])
    s.run("Get-ChildItem -Force -Name")
    s.cwd = home() / "own"
    s.cwd.mkdir()
    s.run("mud new mine")
    s.cd("mine")
    s.run("mud add fmt")
    s.write("src/main.cpp", FMT_MAIN)
    s.run("mud run", has=["hello from fmt"], lacks=["Building fmt"])
    s.run("mud build --release")
    s = Session(report, "136 the colleague, with a MUD_HOME of their own", "PowerShell", TEAM / "separate")
    s.run("mud status", code="any")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("Get-ChildItem -Force -Name")


def several_again(report):
    """The first user again, after the colleague."""
    s = Session(report, "137 the first user again", "PowerShell", TEAM / "shared", MUD_HOME="C:\\team\\mud-home")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("mud build --release", lacks=["Building fmt"])
    s.run("mud add sqlite3; mud build")
    s.run("mud clean")
    s = Session(report, "138 the first user again, with a MUD_HOME of their own", "PowerShell", TEAM / "separate")
    s.run("mud run", has=["hello from fmt"])
    s.run("mud run", has=["hello from fmt"], lacks=["Building", "Configuring"])
    s.run("Get-ChildItem -Force -Name")


# ---------------------------------------------------------------- the store after a week


def commands_of(page, heading):
    """The lines for PowerShell below `heading` of a page."""
    text = (REPO / page).read_text(encoding="utf-8").split(heading + "\n")[1].split("\n#")[0]
    return re.search(r"^```powershell\n(.*?)^```$", text, re.M | re.S)[1].splitlines()


def housekeeping(report):
    install(report)
    work = home() / "week"
    store = Path(os.environ["LOCALAPPDATA"], "mud")
    sizes = ("Get-ChildItem {} -Directory | ForEach-Object {{ '{{0,8:n1}} MB  {{1}}' -f ((Get-ChildItem $_.FullName "
             "-Recurse -File -Force | Measure-Object Length -Sum).Sum / 1MB), $_.Name }}")

    def after_a_week(report):
        s = Session(report, "140 a week of projects", "PowerShell", work)
        git_user(s)
        s.run("mud doctor")
        make_notes(s)
        s.cd("..")
        make_packed(s)
        s.cd("..")
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud add fmt")
        s.write("src/main.cpp", FMT_MAIN)
        s.run("mud run", has=["hello from fmt"])
        s.run("mud build --release")
        s.note("an older version of fmt was tried, and is not used any more")
        s.run("mud update fmt@11.2.0", code="any")
        s.run("mud remove fmt; mud add fmt@11.2.0; mud run", has=["hello from fmt"])
        s.run("mud remove fmt; mud add fmt; mud run", has=["hello from fmt"])
        s.note("what takes the space?")
        s.run("mud doctor")
        s.run("mud --help")
        s.run("mud help --all | Select-String 'space|store|disk'")
        s.run(sizes.format("$env:LOCALAPPDATA\\mud"))
        s.run(sizes.format("$env:LOCALAPPDATA\\mud\\store"))
        s.run(sizes.format(".mud"))
        s.note("which of these does no project use?")
        s.run("Get-ChildItem $env:LOCALAPPDATA\\mud\\store\\fmt-* | ForEach-Object { $_.Name; Get-ChildItem $_ -Name }")
        for guess in ("mud clean --help", "mud clean --all", "mud gc", "mud cache", "mud store", "mud prune", "mud clean --store"):
            s.run(guess, code="any")

    def free_space(report):
        s = Session(report, "141 free space, as the page says", "PowerShell", work / "notes")
        said = commands_of("docs/how-it-works.md", "### Free space")[0]
        for folder in ("build", "src", "store"):
            s.run(said.replace("\\src", f"\\{folder}"))
            s.run("mud run", has=["a note"])
            s.run("mud status")
        s.run("mud doctor")
        s.shell = "cmd.exe"
        s.run("rmdir /s /q %LOCALAPPDATA%\\mud\\src %LOCALAPPDATA%\\mud\\store")
        s.run("mud tree")
        s.run("mud status")
        s.run("mud test", has=["100% tests passed"])
        s.shell = "PowerShell"
        s.note("one library of it, and the tools")
        s.run("Remove-Item -Recurse -Force $env:LOCALAPPDATA\\mud\\store\\sqlite3-*; mud run", has=["a note"])
        s.run("Remove-Item -Recurse -Force $env:LOCALAPPDATA\\mud\\tools; mud run", has=["a note"])
        s.run("Remove-Item -Recurse -Force $env:LOCALAPPDATA\\mud; mud run", has=["a note"])

    def move(report):
        drive = str(another_drive())[:2]
        s = Session(report, "142 MUD_HOME on another drive", "PowerShell", work / "notes")
        s.run("mud build --release")
        s.run("mud -C ../hello build")
        s.run("mud -C ../packed build")
        moving, setting = commands_of("docs/how-it-works.md", "### Move it to another disk")
        s.run(moving.replace("D:", drive) + " | Select-Object -Last 12", code="any")
        if store.exists():
            s.problem(moving, f"leaves {store} there")
        s.run(setting.replace("D:", drive))
        s.env["MUD_HOME"] = f"{drive}\\mud"
        s.note("a new window")
        s.run("mud doctor", has=[f"{drive}\\mud"])
        s.run("mud status")
        s.run("mud run", has=["a note"])
        s.run("mud run", has=["a note"], lacks=["Building", "Configuring"])
        s.run("mud test", has=["100% tests passed"])
        s.run("mud build --release")
        s.run("git status --short; Get-ChildItem -Force -Name")
        s.cd("../packed")
        s.run("mud run", has=["packed with zlib"])
        s.run("mud test", has=["100% tests passed"])
        s.run("Get-ChildItem -Force -Name")
        s.note("a program that was built before, started by hand")
        s.run("..\\hello\\.mud\\build\\dev\\bin\\hello.exe", has=["hello from fmt"])
        s.cd("../hello")
        s.run("mud clean")
        s.run("mud run", has=["hello from fmt"])
        s.run("Test-Path $env:LOCALAPPDATA\\mud")
        s.note("one window still has the old setting")
        del s.env["MUD_HOME"]
        s.run("mud run", has=["hello from fmt"])
        s.note("how people write the variable")
        for number, value in enumerate((f'"{drive}\\mud"', f"{drive}\\mud\\", f"{drive}/mud", "mud", "Z:\\mud", f"{drive}",
                                        "%LOCALAPPDATA%\\mud", "~\\mud", f"{drive}\\my tools\\mud", "C:\\Program Files\\mud")):
            s.cwd = work / f"written-{number}"
            s.cwd.mkdir()
            s.shell = "cmd.exe"
            s.note(f"MUD_HOME={value}")
            s.env["MUD_HOME"] = value
            s.run("mud doctor", code="any")
            s.run("mud new hello")
            s.cd("hello")
            wrong = value[0] in '"~%' or value.startswith("Z:")
            told = ["MUD_HOME"] if wrong else ["hello from fmt"]
            s.run("mud add fmt", code=1 if wrong else 0)
            s.write("src/main.cpp", FMT_MAIN)
            s.run("mud run", code=1 if wrong else 0, has=told)
            s.run("dir /b /a .. .", lacks=["~", "%LOCALAPPDATA%"])

    def uninstall(report):
        s = Session(report, "143 uninstall", "PowerShell", work / "hello", MUD_DOWNLOAD_URL=SERVER)
        s.env["MUD_HOME"] = f"{str(another_drive())[:2]}\\mud"
        s.run("mud run", has=["hello from fmt"])
        shown = s.run(f"irm {SERVER}/install.ps1 | iex", has=["to uninstall"])
        told = re.search(r"^ +(Remove-Item .*)$", shown.text, re.M)
        s.run(told[1])
        s.run("mud --version", code="any")
        s.note("what is left")
        s.run("Test-Path $env:MUD_HOME; Test-Path $env:LOCALAPPDATA\\mud; Get-ChildItem -Name $env:USERPROFILE\\.local\\bin; "
              "[Environment]::GetEnvironmentVariable('Path', 'User'); [Environment]::GetEnvironmentVariable('MUD_HOME', 'User')")
        s.run("Get-ChildItem -Force -Name")
        s.run("Select-String -Path (Get-ChildItem ~ -Recurse -File -Force -Depth 3 -Include *profile*, .gitconfig -ErrorAction "
              "SilentlyContinue) -Pattern mud", code="any")

    def scoop(report):
        s = Session(report, "144 Scoop", "PowerShell", home())
        s.note("not a command of mud's pages: Scoop itself")
        s.run("irm get.scoop.sh -OutFile C:\\first-hour\\scoop.ps1; C:\\first-hour\\scoop.ps1 -RunAsAdmin")
        s.env["PATH"] += f";{home()}\\scoop\\shims"
        for line in re.findall(r"^scoop .*$", (REPO / "docs/getting-started.md").read_text(encoding="utf-8"), re.M):
            s.run(line)
        s.run("mud --version")
        s.cd("scooped")
        s.cwd.mkdir()
        s.run("mud doctor")
        s.run("mud new hello")
        s.cd("hello")
        s.run("mud run", has=["Hello from hello!"])
        s.run("scoop update; scoop update mud")
        s.run("scoop uninstall mud")
        s.run("mud --version", code="any")
        s.note("what docs/getting-started.md says is left, and how it goes")
        s.run('Remove-Item -Recurse -Force "$env:LOCALAPPDATA\\mud"')
        s.run("Test-Path $env:LOCALAPPDATA\\mud; Get-ChildItem ~\\scoop\\apps -Name", has=["False"])

    chapters(report, after_a_week, free_space, move, uninstall, scoop)


# ---------------------------------------------------------------- a build server


class Server:
    """The workflow of docs/continuous-integration.md on this machine: its steps, one after another, as
    the runner of GitHub starts them, each run in a new folder; and the cache, kept as actions/cache
    keeps it."""

    def __init__(self, report, repository, workflow, folder):
        self.report = report
        self.repository = repository
        self.workflow = workflow
        self.folder = folder  # of the runs, always the same, as at GitHub
        self.caches = folder.parent / "caches"
        self.caches.mkdir(parents=True)
        self.number = 0
        jobs = workflow.split("    steps:\n")[1]
        self.steps = [self.step(text) for text in re.split(r"^      - ", jobs, flags=re.M)[1:]]

    @staticmethod
    def step(text):
        text = re.sub(r"^        ", "", text, flags=re.M)
        found = dict(re.findall(r"^([\w-]+): (?!\|)(.*)$", text, re.M))
        block = re.search(r"^run: \|\n((?:  .*\n?)+)", text, re.M)
        if block:
            found["run"] = re.sub(r"^  ", "", block[1], flags=re.M)
        found["text"] = text
        return found

    def variables(self):
        top = self.workflow.split("\nenv:\n")[1].split("\njobs:")[0]
        given = dict(re.findall(r"^  (\w+): (.*)$", top, re.M))
        # The mud to test, not the one that is released.
        return {**given, "MUD_HOME": str(self.folder / "mud-home"), "MUD_DOWNLOAD_URL": SERVER,
                "CI": "true", "GITHUB_ACTIONS": "true", "GIT_PAGER": "cat"}

    def key(self):
        kept = hashlib.sha256()
        for name in ("mud.lock", "mud.toml"):
            path = self.folder / "project" / name
            if path.exists():
                kept.update(hashlib.sha256(path.read_bytes()).digest())
        return kept.hexdigest()[:16]

    def run(self, title, damage=None, expected=None, has=()):
        """One run. `damage(folder of mud)` is done to what the cache gave back. `expected`: the exit
        code of the steps by name, when not 0, which say each of `has`; a step that fails ends the run."""
        self.number += 1
        if self.folder.exists():
            subprocess.run(["cmd.exe", "/c", "rmdir", "/s", "/q", str(self.folder)], check=False)
        s = Session(self.report, f"150 run {self.number} of the workflow", "PowerShell 7", self.folder)
        s.note(title)
        path_file = self.folder.parent / "github-path"
        path_file.write_text("", encoding="utf-8")
        s.env = {**os.environ, **self.variables(), "GITHUB_PATH": str(path_file)}
        key = hit = None
        for step in self.steps:
            if step.get("if") == "runner.os != 'Windows'":
                continue
            s.note(f"step: {step.get('name', step.get('uses'))}")
            s.cwd = self.folder / step.get("working-directory", "")
            if step.get("uses", "").startswith("actions/checkout"):
                s.run(f"git clone -q '{self.repository}' project")
            elif step.get("uses", "").startswith("actions/cache"):
                key = self.key()
                kept = sorted(self.caches.glob("*.tar"), key=os.path.getmtime)
                hit = (self.caches / f"{key}.tar").exists()
                chosen = self.caches / f"{key}.tar" if hit else kept[-1] if kept else None
                s.note(f"the cache: {'this key' if hit else 'an older one' if chosen else 'nothing'}")
                if chosen:
                    self.tar("-xf", chosen)
                    if damage:
                        damage(self.folder / "mud-home")
            else:
                shown = s.run("$ErrorActionPreference = 'stop'\n" + step["run"], code="any")
                wanted = (expected or {}).get(step["name"], 0)
                if (shown.code != 0) != (wanted != 0):
                    s.problem(step["name"], f"exit {shown.code}")
                for part in has if wanted else ():
                    if part not in shown.text:
                        s.problem(step["name"], f"does not say `{part}`")
                s.env["PATH"] = ";".join([*path_file.read_text(encoding="utf-8-sig").split("\n")[::-1], os.environ["PATH"]]).strip(";")
                if shown.code != 0:
                    return False
        if not hit:
            self.tar("-cf", self.caches / f"{key}.tar",
                     *[f"mud-home/{name}" for name in ("store", "src", "tools", "pins", "resolved")
                       if (self.folder / "mud-home" / name).exists()])
        return True

    def tar(self, how, archive, *paths):
        # The program and the arguments of actions/cache.
        subprocess.run(["C:/Program Files/Git/usr/bin/tar.exe", "--posix", how, archive.as_posix(), "-P", "-C",
                        self.folder.as_posix(), "--force-local", *paths], check=True)


def pipeline(report):
    page = (REPO / "docs/continuous-integration.md").read_text(encoding="utf-8")
    workflow = re.search(r"^```yaml\n(name: CI\n.*?)^```$", page, re.M | re.S)[1]
    install(report)
    s = Session(report, "149 a small repository", "PowerShell", home() / "src")
    git_user(s)
    s.run("mud new tally")
    s.cd("tally")
    s.run("mud add fmt")
    s.run("mud add doctest --dev")
    s.write("include/tally/count.hpp", "#pragma once\n#include <string>\n\nstd::string count(int number);\n")
    s.write("src/count.cpp", '#include <fmt/format.h>\n#include <tally/count.hpp>\n\n'
            'std::string count(int number) { return fmt::format("counted {}", number); }\n')
    s.write("src/main.cpp", "#include <cstdio>\n#include <tally/count.hpp>\n\nint main() { std::puts(count(3).c_str()); }\n")
    s.write("tests/count.cpp", "#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN\n#include <doctest/doctest.h>\n"
            '#include <tally/count.hpp>\n\nTEST_CASE("counts") { CHECK(count(3) == "counted 3"); }\n')
    s.write(".github/workflows/ci.yml", workflow)
    s.run("git init -q")
    commit(s, "First")
    server = Server(report, s.cwd, workflow, Path("C:/a/tally/tally"))
    server.run("the first run, without a build on the developer's machine before the commit")
    server.run("the second, with the cache")
    s.note("a library is added and committed without a build")
    s.run("mud add spdlog")
    edit(s, "src/main.cpp", "#include <cstdio>", "#include <cstdio>\n#include <spdlog/spdlog.h>")
    commit(s, "Add spdlog")
    server.run("with a library that brings another, or finds one that is there")
    s.run("mud build")
    s.run("git status --short")
    s.run("mud add libpng")
    commit(s, "Add libpng")
    server.run("with a library that brings others, which nobody has built yet", expected={"mud.lock is complete": 1})
    s.run("mud build", timeout=900, slow=600)
    s.run("git --no-pager diff --stat")
    commit(s, "Commit mud.lock")
    server.run("with mud.lock as the build wrote it")

    def entry(root, name):
        return next(path for path in sorted((root / "store").glob(f"{name}-*")) if path.is_dir())

    def overwrite(path, content):
        os.chmod(path, 0o666)
        path.write_bytes(content)

    def library_gone(root):
        next(entry(root, "fmt").glob("**/*.lib")).unlink()

    def library_cut(root):
        for path in root.glob("store/*/**/*.lib"):
            overwrite(path, path.read_bytes()[:1000])

    def library_changed(root):
        for path in root.glob("store/fmt-*/**/*.lib"):
            overwrite(path, bytes(path.stat().st_size))

    def header_emptied(root):
        for path in root.glob("store/fmt-*/include/fmt/format.h"):
            overwrite(path, b"")

    def tools_cut(root):
        for path in (*root.glob("tools/**/ninja.exe"), *root.glob("tools/**/bin/cmake.exe")):
            overwrite(path, path.read_bytes()[:5000])

    def notes_emptied(root):
        for path in (*root.glob("pins/*"), *root.glob("resolved/*")):
            if path.is_file():
                overwrite(path, b"")

    def half_of_it(root):
        for number, path in enumerate(sorted(path for path in root.glob("**/*") if path.is_file())):
            if number % 2:
                os.chmod(path, 0o666)
                path.unlink()

    def store_without_the_rest(root):
        for name in ("src", "tools", "pins", "resolved"):
            subprocess.run(["cmd.exe", "/c", "rmdir", "/s", "/q", str(root / name)], check=False)

    for damage in (library_gone, library_cut, library_changed, header_emptied, tools_cut, notes_emptied, half_of_it,
                   store_without_the_rest):
        try:
            unseen = damage is library_changed  # it has the size it had
            server.run(f"with a damaged cache: {damage.__name__.replace('_', ' ')}", damage,
                       {"Test": 1} if unseen else None, ["a library in the store is damaged: delete "])
        except Exception:
            report.problems.append(f"{damage.__name__} stopped:\n{traceback.format_exc()}")


PARTS = (upgrade, editors, proxies, several, colleague, several_again, housekeeping, pipeline)
