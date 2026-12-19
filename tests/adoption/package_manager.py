"""Adoption of a project that takes its packages from vcpkg (manifest mode) or Conan (CMake
integration): plain CMake builds it, `mud init` then `mud build` builds it with the packages from
the package manager, and `mud add fmt` moves fmt alone to mud (docs/adopting.md).

    python3 tests/adoption/package_manager.py --mud build/mud --manager vcpkg --work <folder>

vcpkg needs VCPKG_ROOT; Conan needs `conan` on PATH. Exits non-zero at the first step that
fails, after printing what it ran."""

import argparse
import os
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXPECTED = 'json {"a":1}'


def remove_tree(path):
    """shutil.rmtree, also of the read-only files git leaves on Windows."""
    def writable(function, name, _):
        os.chmod(name, stat.S_IWRITE)
        function(name)
    shutil.rmtree(path, onerror=writable)


def run(args, cwd, check=True):
    print(f"$ {' '.join(map(str, args))}   (in {cwd})", flush=True)
    started = time.monotonic()
    result = subprocess.run(list(map(str, args)), cwd=str(cwd), capture_output=True, text=True)
    print(result.stdout, end="")
    print(result.stderr, end="", file=sys.stderr)
    print(f"-> exit {result.returncode} in {time.monotonic() - started:.1f}s", flush=True)
    if check and result.returncode != 0:
        sys.exit(f"step failed: {' '.join(map(str, args))}")
    return result


def expect(condition, what):
    if not condition:
        sys.exit(f"check failed: {what}")
    print(f"ok: {what}", flush=True)


def row(output, name):
    for line in output.splitlines():
        if line.split(" ", 1)[0] == name:
            return line
    sys.exit(f"no row for {name} in:\n{output}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mud", required=True)
    parser.add_argument("--manager", choices=["vcpkg", "conan"], required=True)
    parser.add_argument("--work", required=True)
    args = parser.parse_args()
    mud = Path(args.mud).resolve()
    work = Path(args.work).resolve()
    if work.exists():
        remove_tree(work)
    proj = work / "proj"
    shutil.copytree(HERE / args.manager, proj)
    exe = "pmdemo.exe" if os.name == "nt" else "pmdemo"

    if args.manager == "vcpkg":
        toolchain = Path(os.environ["VCPKG_ROOT"]) / "scripts" / "buildsystems" / "vcpkg.cmake"
        label = "vcpkg"
    else:
        run(["conan", "profile", "detect", "--exist-ok"], proj)
        run(["conan", "install", ".", "--output-folder=build", "--build=missing",
             "-s", "build_type=Debug", "-s", "compiler.cppstd=17",
             "-c", "tools.cmake.cmaketoolchain:generator=Ninja"], proj)
        toolchain = proj / "build" / "conan_toolchain.cmake"
        label = "Conan"

    # Plain CMake first: the project builds on this machine without mud.
    plain = work / "plain"
    run(["cmake", "-S", proj, "-B", plain, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug",
         f"-DCMAKE_TOOLCHAIN_FILE={toolchain}"], work)
    run(["cmake", "--build", plain], work)
    expect(EXPECTED in run([plain / exe], work).stdout, "plain CMake's program runs")
    remove_tree(plain)

    started = time.monotonic()
    init = run([mud, "init"], proj)
    manifest = (proj / "mud.toml").read_text(encoding="utf-8")
    print(manifest)
    expect("toolchain = " in manifest, "mud init found the toolchain file")
    expect('"fmt"' in manifest and '"nlohmann_json"' in manifest,
           "mud init left fmt and nlohmann_json to the package manager")
    expect(label in row(init.stdout, "fmt"), f"the table says fmt comes from {label}")
    ran = run([mud, "run"], proj)
    expect(EXPECTED in ran.stdout, "mud init then mud run works")
    print(f"clone-to-built (mud init + mud run): {time.monotonic() - started:.1f}s")

    added = run([mud, "add", "fmt"], proj)
    expect("Removing" in added.stderr, "mud add fmt took fmt off the list")
    manifest = (proj / "mud.toml").read_text(encoding="utf-8")
    print(manifest)
    expect('"fmt"' not in manifest and '"nlohmann_json"' in manifest, "only fmt moved")
    ran = run([mud, "run"], proj)
    expect(EXPECTED in ran.stdout, "mud run after the move works")
    status = run([mud, "status"], proj)
    expect("mud store" in row(status.stdout, "fmt"), "fmt comes from the mud store")
    expect(label in row(status.stdout, "nlohmann_json"),
           f"nlohmann_json still comes from {label}")
    print("all steps passed")


if __name__ == "__main__":
    main()
