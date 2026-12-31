"""Says what ends a program with MoltenVK on this Mac: run.py <mud> <prebuilt libMoltenVK.dylib>"""
import glob, json, os, shutil, subprocess, sys, tempfile, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
mud, upstream = (str(Path(p).resolve()) for p in sys.argv[1:3])
base = Path(tempfile.mkdtemp()).resolve()
env = {**os.environ, "MUD_HOME": str(base / "home"), "MUD_INDEX": "builtin", "NO_COLOR": "1"}


def run(title, command, cwd=base, limit=120, keep=200, **more):
    print(f"\n##### {title}: {' '.join(map(str, command))} {more or ''}", flush=True)
    try:
        done = subprocess.run(command, cwd=cwd, env={**env, **more}, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=limit)
        text, code = done.stdout.decode(errors="replace"), done.returncode
    except subprocess.TimeoutExpired as stopped:
        text, code = (stopped.stdout or b"").decode(errors="replace"), "timeout"
    lines = [line for line in text.splitlines() if not line.startswith(("\tVK_", "\t\tVK_"))]
    print("\n".join(lines[-keep:]) + f"\n-> {code}", flush=True)
    return code


def debugger(title, *command, cwd=base):
    run(title, ["lldb", "-b", "-o", "run", "-k", "thread info", "-k", "bt 45", "-k", "quit 1", "--", *command], cwd, 300)


def reports():
    time.sleep(8)
    for name in glob.glob(os.path.expanduser("~/Library/Logs/DiagnosticReports/*.ips")):
        head, _, body = Path(name).read_text(errors="replace").partition("\n")
        try:
            r = json.loads(body)
        except ValueError:
            continue
        print(f"\n##### report {name}\n{r.get('exception')} {r.get('termination')}\nasi: {json.dumps(r.get('asi'))}")
        for t in r.get("threads", []):
            if t.get("triggered"):
                for f in t["frames"][:40]:
                    print("  ", r["usedImages"][f["imageIndex"]].get("name"), f.get("symbol"), f.get("symbolLocation"))
        Path(name).rename(name + ".seen")


run("system", ["system_profiler", "SPDisplaysDataType"])
run("version", ["sw_vers"])
sdk = ["-framework", "Metal", "-framework", "Foundation", "-framework", "CoreGraphics"]
run("compile", ["clang++", "-std=c++20", "-fobjc-arc", "-w", HERE / "metal.mm", *sdk, "-o", "metal"])
for what in ("list", "setters", "texture", "sampler", "pointer", "counters", "alignment", "queue"):
    if run("Metal", ["./metal", what]):
        debugger("Metal in lldb", "./metal", what)

app = base / "app"
shutil.copytree(HERE / "app", app)
run("build", [mud, "build"], app, 2400, 30)
program = str(app / ".mud/build/dev/bin/probe")
ours = [p for p in glob.glob(str(base / "home/store/moltenvk-*/lib/libMoltenVK.dylib"))]
print("ours:", ours)
aborts = False
for name, library in (("upstream", upstream), ("ours", ours[0] if ours else "none")):
    code = run(name, [program, library])
    if code:
        aborts = aborts or name == "ours"
        debugger(f"{name} in lldb", program, library)
    for setting in ({"MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS": "0"}, {"MVK_CONFIG_USE_MTLHEAP": "0"},
                    {"MVK_CONFIG_LOG_LEVEL": "4", "MVK_CONFIG_DEBUG": "1"}):
        run(name, [program, library], keep=25, **setting)
reports()
if not aborts:
    engine = base / "engine-start"
    shutil.copytree(HERE.parents[1] / "examples/engine-start", engine)
    run("build the engine", [mud, "build"], engine, 5400, 30)
    run("engine", [".mud/build/dev/bin/engine-start"], engine)
    debugger("engine in lldb", ".mud/build/dev/bin/engine-start", cwd=engine)
    debugger("graphics in lldb", ".mud/build/dev/bin/test_graphics", cwd=engine)
    reports()
