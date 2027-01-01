"""cmark and ninja from their CMake files to none: `mud init --pure`, the edits in EDITS, `mud compare`,
and both builds' tests. Prints the files as written, and writes out/."""
import os, pathlib, shutil, subprocess, sys

WIN = os.name == "nt"
WORK = pathlib.Path(os.environ["WORK"]).resolve()
OUT = pathlib.Path("out").resolve()
MUD = str(pathlib.Path("build/mud.exe" if WIN else "build/mud").resolve())
PROJECTS = {
    "cmark": ("https://github.com/commonmark/cmark", "c9de3637419413349f4e8b71cc247cd52e3d7317"),
    "ninja": ("https://github.com/ninja-build/ninja", "c81aa3f9d4656974ddff6fa108705dc266b7cebf"),
}
# What a person writes after reading the first version: added to build.pure.cmake.
EDITS = {"cmark": "", "ninja": "" if WIN else """
set(browse_py "${CMAKE_CURRENT_BINARY_DIR}/build/browse_py.h")
add_custom_command(OUTPUT "${browse_py}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/build"
  COMMAND src/inline.sh kBrowsePy < src/browse.py > "${browse_py}"
  DEPENDS "${MUD_PROJECT_DIR}/src/browse.py" "${MUD_PROJECT_DIR}/src/inline.sh"
  WORKING_DIRECTORY "${MUD_PROJECT_DIR}" VERBATIM)
target_sources(bin_ninja PRIVATE "${browse_py}")
"""}


def run(name, *args):
    done = subprocess.run([MUD, *args], cwd=WORK / name, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=1500)
    text = done.stdout.decode("utf-8", "replace")
    lines = text.splitlines()
    shown = lines if len(lines) < 120 else lines[:20] + ["..."] + lines[-80:]
    print(f"$ mud {' '.join(args)}   # exit {done.returncode}\n" + "\n".join(shown), flush=True)
    (OUT / f"{name}.{'-'.join(args)}.log").write_text(text, encoding="utf-8")
    return done.returncode


OUT.mkdir(exist_ok=True)
WORK.mkdir(parents=True)
bad = []
for name, (url, rev) in PROJECTS.items():
    print(f"=== {name}", flush=True)
    folder = WORK / name
    folder.mkdir()
    for command in (["init", "-q"], ["remote", "add", "origin", url], ["fetch", "-q", "--depth", "1", "origin", rev], ["checkout", "-q", "FETCH_HEAD"]):
        subprocess.run(["git", *command], cwd=folder, check=True)
    codes = {"init": run(name, "init", "--pure")}
    for file in ("mud.pure.toml", "build.pure.cmake"):
        if (folder / file).exists():
            shutil.copy(folder / file, OUT / f"{name}.{file}")
            text = (folder / file).read_text(encoding="utf-8")
            code = sum(1 for line in text.splitlines() if line.strip() and not line.startswith("#"))
            print(f"--- {file}: {code} lines of code, {sum(line.startswith('#') for line in text.splitlines())} of comments\n" + text, flush=True)
    codes["first compare"] = run(name, "compare")
    with open(folder / "build.pure.cmake", "a", encoding="utf-8") as script:
        script.write(EDITS[name])
    codes["compare"] = run(name, "compare")
    codes["compare --release"] = run(name, "compare", "--release")
    codes["test --pure"] = run(name, "test", "--pure", "--release")
    codes["test"] = run(name, "test", "--release")
    print(name, codes, flush=True)
    bad += [f"{name}: {what}" for what, code in codes.items() if code != 0 and what != "first compare"]
sys.exit(", ".join(bad) or 0)
