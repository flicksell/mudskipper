#!/usr/bin/env python3
"""Times what a user waits for, with one or more mud binaries on the same machine."""
import json, os, re, shutil, statistics, stat, subprocess, sys, tempfile, threading, time
from pathlib import Path

EXE = ".exe" if os.name == "nt" else ""


def remove(path):
    def again(function, name, _):
        os.chmod(os.path.dirname(name), 0o700)
        os.chmod(name, 0o700)
        function(name)
    if Path(path).exists():
        shutil.rmtree(path, onerror=again)


def run(args, cwd, env, show=False):
    """Seconds, exit code and the lines of stderr with when each came."""
    start = time.perf_counter()
    process = subprocess.Popen([str(a) for a in args], cwd=cwd, env=env, stdout=subprocess.DEVNULL,
                               stderr=subprocess.PIPE, stdin=subprocess.DEVNULL)
    lines = []
    for line in process.stderr:
        lines.append((time.perf_counter() - start, line.decode("utf-8", "replace").rstrip()))
    code = process.wait()
    took = time.perf_counter() - start
    if show or code:
        for at, line in lines:
            if code or not line.startswith("["):
                print(f"    {at:7.2f}  {line[:220]}")
        print(f"    {took:7.2f}  exit {code}")
    sys.stdout.flush()
    return took, code, lines


def repeated(args, cwd, env, times=12):
    took = [run(args, cwd, env)[0] for _ in range(times)]
    return min(took), statistics.median(took)


OPEN = """cmake_minimum_required(VERSION 3.20)
project(shapes LANGUAGES C CXX)
find_package(Threads REQUIRED)
find_package(ZLIB)
add_library(shapes src/shapes.cpp)
target_include_directories(shapes PUBLIC src)
add_executable(draw src/main.cpp)
target_link_libraries(draw PRIVATE shapes Threads::Threads)
"""


def main():
    results = {}
    for spec in sys.argv[1:]:
        name, mud = spec.split("=", 1)
        mud = str(Path(mud).resolve())
        out = results[name] = {}
        print(f"\n======== {name}: {mud}")
        root = Path(tempfile.mkdtemp(prefix="mudtiming-")).resolve()
        env = {k: v for k, v in os.environ.items() if not k.startswith("MUD_")}
        env["MUD_HOME"] = str(root / "home")

        print("-- fresh machine: new, add fmt, run")
        run([mud, "new", "hello"], root, env)
        took, _, _ = run([mud, "add", "fmt"], root / "hello", env, True)
        out["add fmt, fresh"] = took
        out["run, fresh (tools, fmt, hello)"] = run([mud, "run"], root / "hello", env, True)[0]

        print("-- first build with the tools there: three dependencies")
        run([mud, "new", "three"], root, env)
        three = root / "three"
        for dep in ("fmt", "zlib", "nlohmann-json"):
            run([mud, "add", dep], three, env)
        remove(root / "home" / "store")
        remove(root / "home" / "resolved")
        out["first build, 3 dependencies"] = run([mud, "build"], three, env, True)[0]
        remove(root / "home" / "store")
        remove(root / "home" / "resolved")
        remove(three / ".mud")
        _, _, lines = run([mud, "build", "-v"], three, env)
        shown = [(at, line) for at, line in lines
                 if re.search(r"cmake(\.exe)?'? (-S|--build|--install|-P)|^ {2,}[A-Z][a-z]+ |git ", line)]
        out["configures, 3 dependencies"] = sum(" -S " in line for _, line in shown)
        for at, line in shown:
            print(f"    {at:7.2f}  {line[-200:] if ' -S ' in line else line[:160]}")

        print("-- nothing to do")
        low, mid = repeated([mud, "build"], three, env)
        out["no-op, 3 dependencies (min)"], out["no-op, 3 dependencies (median)"] = low, mid
        ninja = next((root / "home" / "tools").glob("ninja-*/**/ninja" + EXE))
        cmake = next(p for p in (root / "home" / "tools").glob("cmake-*/**/bin/cmake" + EXE))
        out["no-op, ninja alone (median)"] = repeated([ninja, "-C", three / ".mud/build/dev"], root, env)[1]
        out["cmake --version (median)"] = repeated([cmake, "--version"], root, env)[1]
        if os.name == "nt":
            vswhere = r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
            out["vswhere (median)"] = repeated([vswhere, "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-format", "json", "-utf8", "-nologo"], root, env)[1]
            (root / "probe.cpp").write_text("_MSC_FULL_VER\n")
            out["cl /EP (median)"] = repeated(["cl", "/nologo", "/EP", "/TP", root / "probe.cpp"], root, env)[1]
        run([mud, "build", "-v"], three, env, True)

        print("-- a CMake project, open")
        for copy in ("open", "plain"):
            (root / copy / "src").mkdir(parents=True)
            (root / copy / "CMakeLists.txt").write_text(OPEN)
            (root / copy / "src/shapes.hpp").write_text("int area(int, int);\n")
            (root / copy / "src/shapes.cpp").write_text('#include "shapes.hpp"\nint area(int a, int b) { return a * b; }\n')
            (root / copy / "src/main.cpp").write_text('#include "shapes.hpp"\nint main() { return area(0, 2); }\n')
        subprocess.run(["git", "init", "-q"], cwd=root / "open", check=True)
        plain = root / "plain"
        start = time.perf_counter()
        # The compiler mud chooses, in the environment this job set up.
        subprocess.run([str(cmake), "-S", str(plain), "-B", str(plain / "b"), "-G", "Ninja",
                        f"-DCMAKE_MAKE_PROGRAM={ninja}", "-DCMAKE_BUILD_TYPE=Debug"],
                       env=env, check=True, stdout=subprocess.DEVNULL)
        subprocess.run([str(cmake), "--build", str(plain / "b")], env=env, check=True, stdout=subprocess.DEVNULL)
        out["plain CMake, first build"] = time.perf_counter() - start
        out["open build, first build"] = run([mud, "build"], root / "open", env, True)[0]
        low, mid = repeated([mud, "build"], root / "open", env)
        out["no-op, open build (min)"], out["no-op, open build (median)"] = low, mid
        out["no-op, plain ninja (median)"] = repeated([ninja, "-C", plain / "b"], root, env)[1]
        run([mud, "build", "-v"], root / "open", env, True)
        remove(root)

    names = list(results)
    table = ["| | " + " | ".join(names) + " |", "|---|" + "---:|" * len(names)]
    for key in results[names[0]]:
        table.append(f"| {key} | " + " | ".join(f"{results[n].get(key, 0):.3f}" for n in names) + " |")
    text = "\n".join(table)
    print("\n" + text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
            f.write(text + "\n")


main()

