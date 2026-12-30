"""Builds tests/measure with each mud given, in both profiles, and runs the programs in turn."""
import os, shutil, subprocess, sys, time
from pathlib import Path
here = Path(__file__).resolve().parent; programs = []
for name, mud in (a.split("=", 1) for a in sys.argv[1:]):
    folder = Path("m", name).resolve(); shutil.copytree(here, folder / "bench")
    env = os.environ | {"MUD_HOME": str(folder / "h"), "MUD_INDEX": "builtin", "NO_COLOR": "1"}
    for profile in ("dev", "release"):
        started = time.monotonic()
        subprocess.run([str(Path(mud).resolve()), "build", *(["--release"] if profile == "release" else [])], cwd=folder / "bench", env=env, check=True)
        print(f"BUILD {name} {profile} {time.monotonic() - started:.0f} s", flush=True)
        programs.append((name, profile, env, mud))
for turn in range(3):
    for name, profile, env, mud in programs:
        r = subprocess.run([str(Path(mud).resolve()), "run", *(["--release"] if profile == "release" else [])], cwd=Path("m", name, "bench"), env=env, capture_output=True, text=True)
        print("RESULT", name, profile, r.returncode, " ".join(r.stdout.split()), flush=True)
