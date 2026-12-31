"""Builds each project named on the command line with its own CMake files and then from mud.toml and
build.cmake alone, runs the tests of both, and compares what they compile. Writes out/<project>.json."""
import json, os, pathlib, platform, re, shutil, subprocess, sys, time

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
    "zopfli": ("https://github.com/google/zopfli", "176f11828f20d4bcf3e002f0f893039b92e3aaaa", ".", [], ""),
    "md4c": ("https://github.com/mity/md4c", "f9e5eb232b95b737373ae706648cb75bd259ed1a", ".", [], ""),
    "lz4": ("https://github.com/lz4/lz4", "9ee3b8ac10430d2899160d578dc5c247abb5e5bd", "build/cmake", [], ""),
    "spdlog": ("https://github.com/gabime/spdlog", "c8143c8df9ba3c3034be0e8f7b0a48409d1914d1", ".", ["SPDLOG_BUILD_TESTS=ON"], ""),
    "FTXUI": ("https://github.com/ArthurSonzogni/FTXUI", "df42a68fbc2156e7463ceb74478dd6805e21ca12", ".", ["FTXUI_BUILD_TESTS=ON"], ""),
    "ctre": ("https://github.com/hanickadot/compile-time-regular-expressions", "62b060684d571df4dfab0fafeeddcf524db7c99e", ".", [], ""),
    "tabulate": ("https://github.com/p-ranav/tabulate", "1370efbacc584360a78e3856db41b1191b5894e9", ".", ["tabulate_BUILD_TESTS=ON"], ""),
    "tinyrenderer": ("https://github.com/ssloy/tinyrenderer", "97eb7a480e762285899a93c5d21e70a79e60782e", ".", [], ""),
    "cJSON": ("https://github.com/DaveGamble/cJSON", "6d9f2443ab071f86e5d9b43025a40929ec41c46c", ".", ["ENABLE_CJSON_UTILS=ON", "BUILD_SHARED_LIBS=OFF"], ""),
    "yaml-cpp": ("https://github.com/jbeder/yaml-cpp", "fce6a3c2ead8ac4146e7f6345f8e34b63f989311", ".", ["YAML_CPP_BUILD_TESTS=ON", "YAML_BUILD_SHARED_LIBS=OFF"], ""),
    "fineftp-server": ("https://github.com/eclipse-ecal/fineftp-server", "12ad318404553dca8f27ba55b31de4b822a80bdb", ".", ["BUILD_SHARED_LIBS=OFF", "FINEFTP_SERVER_BUILD_TESTS=ON"], ""),
    "wasm3": ("https://github.com/wasm3/wasm3", "28ecb9af6d2040e474a70f7cb7f43666740141fb", ".", [], ""),
    "SimpleNES": ("https://github.com/amhndu/SimpleNES", "fad86afe6e051ee8d0144a598f7d59a78a1e34d6", ".", [], ""),
    "raylib-game-template": ("https://github.com/raysan5/raylib-game-template", "f97acd5ed5dbfb10c0c425e0bf358a1089ba6b25", ".", [], ""),
    "Craft": ("https://github.com/fogleman/Craft", "d6888a6e1e54340358ce25b1220f410541360b6b", ".", [], ""),
    "btop": ("https://github.com/aristocratos/btop", "90b0b43b2b830402937735be7bb6465abafa3a1a", ".", ["BUILD_TESTING=ON"], ""),
    "slop": ("https://github.com/naelstrof/slop", "b0228305332da465d536cae533895934ab0ac58b", ".", [], ""),
}
ONLY = {"slop": ["Linux"], "btop": ["Linux", "Darwin"], "Craft": ["Linux", "Darwin"]}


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
    return sum(1 for p in paths if p.exists() for line in open(p, encoding="utf8", errors="replace") if line.strip() and not line.strip().startswith("#"))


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
    run(["git", "submodule", "update", "--init", "--depth", "1"], src, log("git"))

    for key, tool in (("CC", "gcc-14"), ("CXX", "g++-14")):  # btop needs std::ranges::to
        os.environ.pop(key, None)
        if name == "btop" and platform.system() == "Linux":
            os.environ[key] = tool
    env = visual_studio()
    r["cmake_configure"], _ = run([cmake, "-S", src / top, "-B", ref, "-G", "Ninja", f"-DCMAKE_MAKE_PROGRAM={ninja}",
                                   "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", *[f"-D{o}" for o in options]], WORK, log("cmake"), env)
    r["cmake_build"], r["cmake_seconds"] = run([cmake, "--build", ref, "--", "-k", "0"], WORK, log("cmake"), env)
    only = ["-R", "^unittest$"] if name == "ccache" and WIN else []
    run([ctest, "--output-on-failure", "--timeout", "600", *(["-E", leave] if leave else []), *only], ref, log("ctest"), env)
    control = tests(log("ctest"))

    for f in [p for p in pure.rglob("*") if p.is_file() and p.name in ("CMakeLists.txt", "Jolt.cmake") and ".git" not in p.parts]:
        os.chmod(f, 0o666)
        f.unlink()
    for f in (HERE / name).iterdir():
        shutil.copy(f, pure / f.name)
    if name == "ccache":  # its test script reads the names of its suites from test/CMakeLists.txt
        script = pure / "test/run"
        text = script.read_text(encoding="utf8")
        changed = re.sub(r'(?m)^all_suites=.*$', lambda m: 'all_suites="$(cd "$(dirname "$0")/suites" && ls *.bash | sed "s/.bash$//")"', text)
        assert changed != text
        script.write_text(changed, encoding="utf8", newline="\n")
    r["mud_build"], r["mud_seconds"] = run([MUD, "build", "--release"], pure, log("mud"))
    if r["mud_build"]:  # everything that fails, not only the first
        run([cmake, "--build", pure / ".mud/build/release", "--", "-k", "0"], pure, log("mud"), env)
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
    if platform.system() not in ONLY.get(n, [platform.system()]):
        continue
    print("::group::" + n, flush=True)
    try:
        project(n, *t)
    except Exception as e:  # the others still run
        print(f"{n}: {e!r}", flush=True)
    print("::endgroup::", flush=True)
