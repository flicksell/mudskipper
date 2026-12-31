"""Builds each project named on the command line with its own CMake files and then from mud.toml and
build.cmake alone, runs the tests of both, and compares what they compile. Writes out/<project>.json."""
import json, os, pathlib, re, shutil, subprocess, sys, time

HERE = pathlib.Path(__file__).resolve().parent
WORK = pathlib.Path(os.environ.get("WORK", "work")).resolve()
OUT = pathlib.Path("out").resolve()
WIN = os.name == "nt"
MUD = shutil.which("mud") or str(pathlib.Path("build/mud.exe" if WIN else "build/mud").resolve())
LLAMA = ("BUILD_SHARED_LIBS=OFF LLAMA_BUILD_SERVER=OFF LLAMA_BUILD_APP=OFF LLAMA_BUILD_UI=OFF LLAMA_USE_PREBUILT_UI=OFF "
         "LLAMA_OPENSSL=OFF GGML_NATIVE=OFF GGML_OPENMP=OFF GGML_ACCELERATE=OFF GGML_METAL=OFF GGML_BLAS=OFF "
         "LLAMA_BUILD_EXAMPLES=OFF LLAMA_BUILD_POCS=OFF GGML_BUILD_EXAMPLES=OFF").split()
JOLT = "TARGET_SAMPLES=OFF TARGET_VIEWER=OFF JPH_USE_DX12=OFF JPH_USE_VK=OFF JPH_USE_MTL=OFF".split()
P = {
    "ninja": ("https://github.com/ninja-build/ninja", "c81aa3f9d4656974ddff6fa108705dc266b7cebf", ".", [], ""),
    "cmark": ("https://github.com/commonmark/cmark", "c9de3637419413349f4e8b71cc247cd52e3d7317", ".", [], ""),
    "uncrustify": ("https://github.com/uncrustify/uncrustify", "e991e1239a84edee666b12b357b60d25ef0fe18e", ".", [], ""),
    "ccache": ("https://github.com/ccache/ccache", "718e9df378a76290bb2a49b1c111e03c281405d0", ".",
               ["ENABLE_DOCUMENTATION=OFF"], ""),
    "JoltPhysics": ("https://github.com/jrouwe/JoltPhysics", "294d99a680c085d9afcd398a8e38c84854e249eb", "Build", JOLT, ""),
    "llama.cpp": ("https://github.com/ggml-org/llama.cpp", "ffb7903aa2c2712de3d93f150581302a0ab1b04b", ".", LLAMA,
                  "ggml-vocabs|fp8|speculative|download-model|context-model|thread-safety|-py$|kv-cache-scales"),
}


def run(cmd, cwd, log, env=None, limit=3000):
    start = time.time()
    with open(log, "ab") as f:
        try:
            code = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=f, stderr=subprocess.STDOUT, env=env, timeout=limit).returncode
        except subprocess.TimeoutExpired:
            code = -9
    return code, round(time.time() - start)


def tests(log):
    text = open(log, encoding="utf8", errors="replace").read()
    seen = {}
    for name, result in re.findall(r"Test +#\d+: (\S+) \.*\s*(Passed|\*\*\*[A-Za-z ()]+|Subprocess[a-z ]*)", text):
        seen[name] = result.strip("* ")
    return seen


def visual_studio():
    if not WIN:
        return None
    where = subprocess.run([r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe", "-latest", "-property",
                            "installationPath"], capture_output=True, text=True).stdout.strip()
    text = subprocess.run(f'cmd /c ""{where}\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul && set"', capture_output=True, text=True).stdout
    return dict(line.split("=", 1) for line in text.splitlines() if "=" in line)


def code_lines(paths):
    return sum(1 for p in paths for line in open(p, encoding="utf8", errors="replace") if line.strip() and not line.strip().startswith("#"))


def tools():
    probe = WORK / "probe"
    (probe / "src").mkdir(parents=True, exist_ok=True)
    (probe / "mud.toml").write_text('[package]\nname = "probe"\nversion = "0.1.0"\n')
    (probe / "src/main.cpp").write_text("int main() {}\n")
    run([MUD, "build"], probe, OUT / "probe.log")
    home = pathlib.Path(os.environ["MUD_HOME"]) / "tools"
    end = ".exe" if WIN else ""
    find = lambda n: next(p for p in home.rglob(n + end) if p.is_file() and (n == "ninja" or p.parent.name == "bin"))
    return find("cmake"), find("ctest"), find("ninja")


def project(name, cmake, ctest, ninja):
    url, rev, top, options, leave = P[name]
    r = {"project": name}
    log = lambda kind: OUT / f"{name}.{kind}.log"
    src, pure, ref = WORK / name, WORK / (name + "-pure"), WORK / (name + "-cmake")
    src.mkdir(parents=True)
    for c in (["init", "-q"], ["remote", "add", "origin", url], ["fetch", "-q", "--depth", "1", "origin", rev], ["checkout", "-q", "FETCH_HEAD"]):
        run(["git", *c], src, log("git"))
    shutil.copytree(src, pure, symlinks=True)

    env = visual_studio()
    r["cmake_configure"], _ = run([cmake, "-S", src / top, "-B", ref, "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={ninja}",
                                   "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *[f"-D{o}" for o in options]], WORK, log("cmake"), env)
    r["cmake_build"], r["cmake_seconds"] = run([cmake, "--build", ref], WORK, log("cmake"), env)
    only = ["-R", "^unittest$"] if name == "ccache" and WIN else []
    run([ctest, "--output-on-failure", "--timeout", "600", *(["-E", leave] if leave else []), *only], ref, log("ctest"), env)
    control = tests(log("ctest"))

    for f in [p for p in pure.rglob("*") if p.is_file() and p.name in ("CMakeLists.txt", "Jolt.cmake") and ".git" not in p.parts]:
        f.unlink()
    for f in (HERE / name).iterdir():
        shutil.copy(f, pure / f.name)
    r["mud_build"], r["mud_seconds"] = run([MUD, "build", "--release"], pure, log("mud"))
    if r["mud_build"] == 0:
        run([MUD, "test", "--release", *(["unittest"] if only else [])], pure, log("mudtest"))
    mine = tests(log("mudtest")) if r["mud_build"] == 0 else {}
    ok = lambda t: sum(v == "Passed" for v in t.values())
    r["tests"] = {"cmake": f"{ok(control)} of {len(control)}", "mud": f"{ok(mine)} of {len(mine)}",
                  "cmake_not_passed": {k: v for k, v in control.items() if v != "Passed"},
                  "mud_not_passed": {k: v for k, v in mine.items() if v != "Passed"}}
    r["lines"] = {"mud.toml": code_lines([HERE / name / "mud.toml"]), "build.cmake": code_lines([HERE / name / "build.cmake"])}
    if (pure / "compile_commands.json").exists() and (ref / "compile_commands.json").exists():
        r["compare"] = subprocess.run([sys.executable, HERE / "compare.py", src, ref, pure], capture_output=True, text=True).stdout.splitlines()
    (OUT / f"{name}.json").write_text(json.dumps(r, indent=1))
    print(json.dumps(r, indent=1), flush=True)
    if r["mud_build"]:
        text = open(log("mud"), encoding="utf8", errors="replace").read()
        print("\n".join(x for x in text.splitlines() if re.search(r"error|FAILED|undefined|unresolved|help:", x))[:6000], flush=True)
    for t in list(r["tests"]["mud_not_passed"])[:4]:
        text = open(log("mudtest"), encoding="utf8", errors="replace").read()
        i = text.find(f": {t} ")
        print(f"--- {t}\n" + text[max(0, i - 1500):i + 200], flush=True)


OUT.mkdir(exist_ok=True)
WORK.mkdir(parents=True, exist_ok=True)
t = tools()
for n in sys.argv[1:]:
    print("::group::" + n, flush=True)
    project(n, *t)
    print("::endgroup::", flush=True)
