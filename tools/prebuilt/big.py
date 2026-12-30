"""Times the first build of the engine example and of a Qt program, and weighs what it leaves in the
store, as it is and as a .tar.gz."""
import io
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile
import time

HERE = pathlib.Path(__file__).resolve().parent
mud, out = pathlib.Path(sys.argv[1]).resolve(), pathlib.Path(sys.argv[2])


class Count(io.RawIOBase):
    def __init__(self):
        self.size = 0

    def writable(self):
        return True

    def write(self, data):
        self.size += len(data)
        return len(data)


def weigh(entry):
    files = [f for f in entry.rglob("*") if f.is_file() and not f.is_symlink()]
    count = Count()
    with tarfile.open(fileobj=count, mode="w|gz", compresslevel=6) as tar:
        tar.add(entry, arcname=entry.name)
    return {"files": len(files), "bytes": sum(f.stat().st_size for f in files), "gz": count.size}


out.mkdir(parents=True)
for name, folder in (("engine", HERE.parents[1] / "examples/engine-start"), ("qt", HERE / "qt")):
    home = pathlib.Path(("C:\\" if sys.platform == "win32" else "/tmp/") + "big-" + name)
    env = {**os.environ, "MUD_HOME": str(home)}
    result = {}
    start = time.monotonic()
    with open(out / f"{name}.txt", "wb") as log:
        result["exit"] = subprocess.run([mud, "build"], cwd=folder, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
    result["seconds"] = round(time.monotonic() - start, 1)
    print((out / f"{name}.txt").read_text(errors="replace")[-3000:])
    # The same with the libraries there and the project built from nothing.
    shutil.rmtree(folder / ".mud", ignore_errors=True)
    start = time.monotonic()
    with open(out / f"{name}-again.txt", "wb") as log:
        result["again_exit"] = subprocess.run([mud, "build"], cwd=folder, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
    result["again_seconds"] = round(time.monotonic() - start, 1)
    result["entries"] = {e.name: weigh(e) for e in sorted((home / "store").iterdir()) if e.is_dir()}
    print(name, {k: v for k, v in result.items() if k != "entries"},
          {k: sum(e[k] for e in result["entries"].values()) for k in ("files", "bytes", "gz")}, flush=True)
    (out / f"{name}.json").write_text(json.dumps(result, indent=1))
    shutil.rmtree(home / "build", ignore_errors=True)
