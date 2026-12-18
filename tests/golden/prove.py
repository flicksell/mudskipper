#!/usr/bin/env python3
"""Proves that every golden expected/CMakeLists.txt is working CMake.

For each case under tests/golden/: copy project/ to a temporary folder, put the expected
file at .mud/gen/CMakeLists.txt, then configure, build, run every executable and run CTest,
the way mud does. Needs cmake, ninja and a C/C++ compiler on PATH. Exits 1 on any failure.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

GOLDEN = Path(__file__).resolve().parent


def run(cmd, cwd):
    """Runs a command; returns (ok, combined output)."""
    result = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return result.returncode == 0, result.stdout


def listed(cmake_text, variable):
    match = re.search(r"^set\(%s (.*)\)$" % variable, cmake_text, re.MULTILINE)
    return [] if match is None or match.group(1) == '""' else match.group(1).split()


def prove(case, work):
    expected = (case / "expected" / "CMakeLists.txt").read_text()
    project = work / case.name
    shutil.copytree(case / "project", project)
    gen = project / ".mud" / "gen"
    gen.mkdir(parents=True)
    (gen / "CMakeLists.txt").write_text(expected)
    build = project / ".mud" / "build" / "dev"

    tests = listed(expected, "MUD_TESTS")
    steps = [
        ["cmake", "-S", ".mud/gen", "-B", ".mud/build/dev", "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Debug", "-DMUD_PROFILE=dev"],
        ["cmake", "--build", ".mud/build/dev"],
    ]
    for cmd in steps:
        ok, output = run(cmd, project)
        if not ok:
            return False, "%s failed:\n%s" % (" ".join(cmd), output)

    lines = []
    bin_dir = build / "bin"
    exes = sorted(p for p in (bin_dir.iterdir() if bin_dir.is_dir() else []) if p.is_file() and os.access(p, os.X_OK)
                  and not p.name.startswith("test_") and (os.name != "nt" or p.suffix == ".exe"))
    bins = listed(expected, "MUD_BINS")
    if len(exes) != len(bins):
        return False, "expected %d executables, found %s" % (len(bins), [p.name for p in exes])
    for exe in exes:
        ok, output = run([str(exe)], project)
        if not ok:
            return False, "%s failed:\n%s" % (exe.name, output)
        lines.append("  ran %s: %s" % (exe.name, output.strip()))

    no_tests = "error" if tests else "ignore"
    ok, output = run(["ctest", "--test-dir", ".mud/build/dev", "--output-on-failure",
                      "--no-tests=" + no_tests], project)
    if not ok:
        return False, "ctest failed:\n%s" % output
    summary = [line for line in output.splitlines() if "tests passed" in line]
    lines.append("  ctest: %s" % (summary[0].strip() if summary else "no tests"))
    return True, "\n".join(lines)


def main():
    cases = sorted(p for p in GOLDEN.iterdir() if (p / "expected" / "CMakeLists.txt").is_file())
    failed = []
    with tempfile.TemporaryDirectory(prefix="mud-golden-") as tmp:
        for case in cases:
            ok, detail = prove(case, Path(tmp))
            print("%s %s" % ("ok  " if ok else "FAIL", case.name))
            print(detail)
            if not ok:
                failed.append(case.name)
    print("\n%d of %d cases proved" % (len(cases) - len(failed), len(cases)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
