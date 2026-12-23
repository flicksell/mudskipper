#!/usr/bin/env python3
"""Runs the corpus with less debug information in the libraries, and records what the build and
store folders held.

    debug_info.py <full|lines|none> <index folder> <out folder> <folder of the runs> -- <command...>

`full` is the index as it is. The others write the compiler's and linker's flags of mud's `dev`
profile into the options of the entries measured, in place."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run  # noqa: E402

ENTRIES = ("abseil", "sdl3", "qt", "qtshadertools", "qtsvg", "qtdeclarative")
LANGUAGES = ("C", "CXX")
KINDS = ("EXE", "SHARED", "MODULE")
INTERVAL = 60


def options(level: str) -> dict[str, str]:
    if level == "full":
        return {}
    if sys.platform == "win32":
        # cl has no option for line tables alone but the undocumented /Zd: what it gives here is
        # what the linker makes of it with /DEBUG.
        compiler = "/Ob0 /Od /RTC1" + (" /Zd" if level == "lines" else "")
        linker = "/INCREMENTAL:NO" + (" /DEBUG" if level == "lines" else "")
        result = {f"CMAKE_{one}_FLAGS_DEBUG": compiler for one in LANGUAGES}
        result |= {f"CMAKE_{one}_LINKER_FLAGS_DEBUG": linker for one in KINDS}
        result["CMAKE_MSVC_DEBUG_INFORMATION_FORMAT"] = ""
        return result
    compiler = "-O2 " + ("-g1 " if level == "lines" else "") + "-DNDEBUG"
    return {f"CMAKE_{one}_FLAGS_RELWITHDEBINFO": compiler for one in LANGUAGES}


def write_options(level: str, index: Path) -> None:
    more = options(level)
    for name in ENTRIES if more else ():
        path = index / f"{name}.toml"
        entry = run.load_toml_file(path)
        entry["options"] = {**entry.get("options", {}), **more}
        path.write_text(run.dump_toml(entry), encoding="utf-8")


def held(folder: Path) -> dict[str, int]:
    """Bytes by the ending of the files' names, a program of Linux under `program`."""
    sizes: dict[str, int] = {}
    for base, _, files in os.walk(folder):
        for name in files:
            path = Path(base, name)
            try:
                size = path.lstat().st_size
                kind = path.suffix.lower()
                if len(kind) > 6 or not kind:
                    kind = "program" if os.access(path, os.X_OK) else "other"
            except OSError:
                continue
            sizes[kind] = sizes.get(kind, 0) + size
    return sizes


class Watch:
    def __init__(self, runs: Path) -> None:
        self.runs, self.most, self.start = runs, {}, time.monotonic()
        self.done = threading.Event()
        self.thread = threading.Thread(target=self.loop, daemon=True)
        self.thread.start()

    def look(self) -> None:
        now = round(time.monotonic() - self.start)
        for part in ("build", "store"):
            for folder in self.runs.glob(f"mud-corpus-*/mud-home/{part}/*"):
                if not folder.is_dir() or folder.name.endswith(".hook"):
                    continue
                sizes = held(folder)
                one = self.most.setdefault(f"{part}/{folder.name}", {"seen": now, "mib": 0})
                one["last"] = now
                total = sum(sizes.values()) >> 20
                if total >= one["mib"]:
                    largest = sorted(sizes.items(), key=lambda item: -item[1])[:8]
                    one["mib"] = total
                    one["kinds"] = {kind: size >> 20 for kind, size in largest}

    def loop(self) -> None:
        while not self.done.wait(INTERVAL):
            self.look()

    def stop(self) -> dict[str, dict]:
        self.done.set()
        self.thread.join()
        self.look()
        return self.most


def main() -> int:
    level, index, out, runs = sys.argv[1], *map(Path, sys.argv[2:5])
    write_options(level, index)
    watch = Watch(runs)
    code = subprocess.run(sys.argv[6:], check=False).returncode
    text = json.dumps({"level": level, "options": options(level), "folders": watch.stop()}, indent=1)
    (out / "debug-info.json").write_text(text, encoding="utf-8")
    print(text)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
