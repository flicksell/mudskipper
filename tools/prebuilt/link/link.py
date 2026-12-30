"""Links main.cpp, compiled here, with the entries each other machine built, and runs it.
Usage: link.py <folder of labels> <out.json> <name of this machine> [compiler ...]"""
import concurrent.futures
import json
import pathlib
import shutil
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
windows = sys.platform == "win32"
stores = pathlib.Path(sys.argv[1]).resolve()
out, machine = pathlib.Path(sys.argv[2]), sys.argv[3]
compilers = sys.argv[4:] or (["cl"] if windows else ["c++"])


def run(command, cwd):
    try:
        done = subprocess.run(command, cwd=cwd, capture_output=True, text=True, errors="replace", timeout=600)
        return done.returncode, done.stdout + done.stderr
    except (OSError, subprocess.TimeoutExpired) as error:
        return -1, str(error)


def one(job):
    compiler, label = job
    entries = [e for e in (stores / label / "store").iterdir() if (e / "include").is_dir() and not e.name.startswith("glfw")]
    includes = [str(e / "include") for e in entries]
    libraries = sorted(str(f) for e in entries for f in e.rglob("*.lib" if windows else "*.a"))
    defines = ["SPDLOG_COMPILED_LIB", "SPDLOG_FMT_EXTERNAL"]
    row = {"consumer": machine, "compiler": compiler, "producer": label, "libraries": len(entries)}
    with tempfile.TemporaryDirectory() as folder:
        if windows:
            compile_ = [compiler, "/nologo", "/c", "/std:c++20", "/EHsc", "/MDd", "/utf-8", "/bigobj", "/Zc:__cplusplus",
                        *("/D" + d for d in defines), *("/I" + i for i in includes), str(HERE / "main.cpp"), "/Fomain.obj"]
            link = ["link", "/nologo", "main.obj", "/OUT:main.exe", *libraries, "ws2_32.lib", "crypt32.lib", "advapi32.lib",
                    "user32.lib", "gdi32.lib", "shell32.lib", "imm32.lib", "dbghelp.lib", "bcrypt.lib"]
            program = ["main.exe"]
        else:
            compile_ = [compiler, "-std=c++20", "-O1", "-c", *("-D" + d for d in defines),
                        *(x for i in includes for x in ("-I", i)), str(HERE / "main.cpp"), "-o", "main.o"]
            group = libraries if sys.platform == "darwin" else ["-Wl,--start-group", *libraries, "-Wl,--end-group"]
            system = ["-framework", "CoreFoundation"] if sys.platform == "darwin" else ["-ldl", "-lm"]
            link = [compiler, "main.o", "-o", "main", *group, "-lpthread", *system]
            program = ["./main"]
        if windows:
            program = [str(pathlib.Path(folder) / "main.exe")]
        for step, command in (("compile", compile_), ("link", link), ("run", program)):
            code, said = run(command, folder)
            if step == "link" and said.strip():
                row["link_says"] = said[:3000]
            if code != 0:
                row.update(result=step + " fails", code=code, says=said[-2500:] if step != "link" else said[:5000])
                if step == "run" and shutil.which("gdb"):
                    row["trace"] = run(["gdb", "-batch", "-ex", "run", "-ex", "bt 12", "-ex", "x/12i $pc-24", "-ex", "info registers", "-ex", "info sharedlibrary", "./main"], folder)[1][-6000:]
                    print(label, code, row["trace"], flush=True)
                return row
        row.update(result="good", says=said.strip()[-200:])
    return row


labels = sorted(p.name for p in stores.iterdir() if (p / "store").is_dir())
versions = {c: (run([c] if windows else [c, "--version"], ".")[1].splitlines() or [""])[0] for c in compilers}
if not windows:
    for c in compilers:
        macros = run([c, "-dM", "-E", "-x", "c++", "/dev/null"], ".")[1]
        versions[c] += " (AVX2 by default)" if "__AVX2__" in macros else ""
with concurrent.futures.ThreadPoolExecutor(4) as pool:
    rows = list(pool.map(one, [(c, label) for c in compilers for label in labels]))
for row in rows:
    row["version"] = versions[row["compiler"]]
    print(row["consumer"], row["version"][:80], "|", row["producer"], "->", row["result"], flush=True)
out.write_text(json.dumps(rows, indent=1))
