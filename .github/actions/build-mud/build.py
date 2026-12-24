#!/usr/bin/env python3
"""Configures and builds mud on a GitHub runner, through ccache (action.yml, beside this file).

ccache can use no stale object: it files each by the content of the compiler, the arguments, and
the content of the source and of every header it includes. When ccache itself cannot be had, the
build runs without it."""

import argparse
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
WINDOWS = os.name == "nt"

VERSION = "4.14.4"
ARCHIVES = {
    ("Linux", "x86_64"): ("linux-x86_64-musl-static.tar.gz", "0bc8e7d2f7f23a9c31d824955d51e6b61eb4ffbe32ae2615696769d87c3a07a2"),
    ("Linux", "aarch64"): ("linux-aarch64-musl-static.tar.gz", "9d0232495e07dc10ba498b33a3650db339b8970ed022f254af6d8270250be490"),
    ("Darwin", ""): ("darwin.tar.gz", "de1429cbcd37d761c5b01153aa99f6f7df7b9a6796d0bd6661bea72782954c72"),
    ("Windows", "AMD64"): ("windows-x86_64.zip", "e3084bd3660319dd27d561edb95e33a926b11ca1617985ea50ed8a2ec24fe80e"),
}


def ccache(folder):
    """The pinned ccache, unpacked into `folder`; None when it cannot be had."""
    system = platform.system()
    found = ARCHIVES.get((system, "" if system == "Darwin" else platform.machine()))
    if not found:
        print(f"no ccache for {system} {platform.machine()}")
        return None
    name, expected = f"ccache-{VERSION}-{found[0]}", found[1]
    folder.mkdir(parents=True, exist_ok=True)
    archive = folder / name
    url = f"https://github.com/ccache/ccache/releases/download/v{VERSION}/{name}"
    got = subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", str(archive), url]).returncode
    if got != 0:
        print("::warning::ccache could not be downloaded; building without it")
        return None
    if hashlib.sha256(archive.read_bytes()).hexdigest() != expected:
        sys.exit(f"{url} is not the file whose hash is written in {Path(__file__).name}")
    if archive.suffix == ".zip":
        with zipfile.ZipFile(archive) as packed:
            packed.extractall(folder)
    else:
        with tarfile.open(archive) as packed:
            packed.extractall(folder)
    programs = [p for p in folder.rglob("ccache.exe" if WINDOWS else "ccache") if p.is_file()]
    return programs[0].resolve()


def developer_prompt(env):
    """`env` with what a Visual Studio developer prompt adds, for this build alone: mud finds the
    compiler by itself, and some of its tests are of that."""
    # Names in upper case, as Python reads them there: Windows gives them no case.
    if "VCTOOLSINSTALLDIR" in env:
        return env
    finder = Path(env["PROGRAMFILES(X86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
    studio = subprocess.run(
        [str(finder), "-latest", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
        check=True, capture_output=True, text=True).stdout.strip()
    script = Path(studio) / "VC/Auxiliary/Build/vcvarsall.bat"
    printed = subprocess.run(f'cmd /d /c ""{script}" x64 >nul && set"', env=env, check=True,
                             capture_output=True, text=True, errors="replace").stdout
    pairs = (line.split("=", 1) for line in printed.splitlines() if "=" in line[1:])
    return {name.upper(): value for name, value in pairs}


def ninja():
    if shutil.which("ninja"):
        return
    if WINDOWS:
        subprocess.run(["choco", "install", "ninja", "--no-progress", "-y"], check=True)
    elif sys.platform == "darwin":
        subprocess.run(["brew", "install", "ninja"], check=True)
    else:
        subprocess.run(["sudo", "apt-get", "update", "-q"], check=True)
        subprocess.run(["sudo", "apt-get", "install", "-y", "-q", "ninja-build"], check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--type", required=True, choices=["Debug", "Release"])
    parser.add_argument("--targets", required=True)
    parser.add_argument("--folder", required=True)
    given = parser.parse_args()

    started = time.monotonic()
    ninja()
    env = dict(os.environ)
    if WINDOWS:
        env = developer_prompt(env)
        env["CC"] = env["CXX"] = "cl"
    elif given.type == "Release":
        env.pop("CC", None)
        env.pop("CXX", None)
    cache = ccache(Path(env.get("RUNNER_TEMP", ROOT / "build")) / "ccache")
    configure = ["cmake", "-S", str(ROOT), "-B", given.folder, "-G", "Ninja",
                 f"-DCMAKE_BUILD_TYPE={given.type}"]
    if cache:
        env.update(CCACHE_DIR=str(ROOT / ".ccache"), CCACHE_BASEDIR=str(ROOT),
                   CCACHE_COMPILERCHECK="content", CCACHE_MAXSIZE="1G")
        configure += [f"-DCMAKE_{language}_COMPILER_LAUNCHER={cache.as_posix()}" for language in ("C", "CXX")]
        if WINDOWS:
            # In each object: ccache cannot keep a .pdb file that all of them write to.
            configure.append("-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=$<$<CONFIG:Debug>:Embedded>")
        subprocess.run([str(cache), "--zero-stats"], env=env, check=True)
    # Looked up here: on Windows a program is not searched for in the PATH it is given.
    cmake = shutil.which("cmake", path=env["PATH"])
    subprocess.run([cmake, *configure[1:]], env=env, check=True)
    # Keeps going after an error, so that one run reports every file that does not compile.
    built = subprocess.run([cmake, "--build", given.folder, "--target", *given.targets.split(), "--", "-k", "0"], env=env)
    if cache:
        subprocess.run([str(cache), "--show-stats"], env=env)
        # What this build did not use is of older sources.
        subprocess.run([str(cache), "--evict-older-than", f"{int(time.monotonic() - started) + 60}s"], env=env)
    sys.exit(built.returncode)


if __name__ == "__main__":
    main()
