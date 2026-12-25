#!/usr/bin/env python3
"""Writes data/measured.json: what the Library Corpus recorded that site/status.json leaves out.

  python3 data/fetch_measured.py

For each measurement site/status.json holds, the same run also recorded how long the library took,
how much disk, which optional packages its configure asked for and did not get, which programs it
ran and which libraries of the machine it used. site/status.py drops all of that. This reads it
from the same runs, with `gh`, and keeps the measurement `status.json` names, no other. It starts
no run. Once site/status.py keeps these fields itself, this script and its file go away.
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from typing import Any

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent.parent / "site"))
from status import MACHINES, load_status  # noqa: E402

# The names CMake's modules give the programs a build runs. Others say nothing to a reader.
PROGRAMS = {
    "PERL_EXECUTABLE": "perl", "PERL": "perl", "PYTHON3_EXECUTABLE": "python3", "python": "python3",
    "GIT_EXECUTABLE": "git", "WAYLAND_SCANNER": "wayland-scanner", "WAYLAND_SCANNER_EXECUTABLE": "wayland-scanner",
    "WaylandScanner_EXECUTABLE": "wayland-scanner", "MAKE": "make", "AWK": "awk", "BASH_EXECUTABLE": "bash",
}
PLAIN = {"perl", "python3", "make", "nmake", "nasm", "meson", "ninja", "gperf", "m4", "sh", "cmake", "cmd", "powershell"}


def machine_libraries(paths: list[str]) -> list[str]:
    """`X11_X11_LIB=/usr/lib/x86_64-linux-gnu/libX11.so` is libX11. Linux only: on macOS what is
    listed is Apple's SDK, which every build has."""
    found = (re.search(r"=?/usr/lib/(?:[^/]+/)?(lib[^/]+?)\.(?:so|a)$", path) for path in paths)
    return sorted({m.group(1) for m in found if m}, key=str.lower)


def measurement(record: dict[str, Any], system: str) -> dict[str, Any]:
    own = next((e for e in record["entries"] if e["name"] == record["name"]), {})
    programs = {PROGRAMS.get(t["entry"], t["entry"]) for t in own.get("tools_used", [])}
    kept = {
        "seconds": round(record["seconds"]),
        # What was built in that time: a library already in the store took none of it.
        "built": [e["name"] for e in record["entries"] if e["newly_built"]],
        "disk_gib": (record.get("disk") or {}).get("peak_gib"),
        "store_gib": (record.get("disk") or {}).get("kept_gib"),
        "optional_not_found": own.get("optional_not_found", []),
        "programs": sorted(p for p in programs if p in PLAIN | set(PROGRAMS.values())),
        "machine_libraries": machine_libraries(own.get("system_paths", [])) if system == "linux" else [],
    }
    return {k: v for k, v in kept.items() if v}


def read_run(run: str) -> dict[tuple[str, str], dict[str, Any]]:
    found = {}
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(
            ["gh", "run", "download", run, "-n", "corpus-merged", "-D", folder],
            check=True, capture_output=True, cwd=HERE,
        )
        for system, machine in MACHINES.items():
            results = Path(folder) / f"{machine}-default" / "results.json"
            if results.is_file():
                for record in json.loads(results.read_text(encoding="utf-8"))["libraries"]:
                    if record["result"] == "pass":
                        found[record["name"], system] = measurement(record, system)
    return found


def main() -> int:
    status = load_status()
    with ThreadPoolExecutor(6) as pool:
        runs = dict(zip(status["runs"], pool.map(read_run, status["runs"])))
    lines = []
    for name, versions in sorted(status["libraries"].items()):
        for systems in versions.values():
            for system, measured in systems.items():
                found = runs[measured["run"]].get((name, system))
                if measured["result"] == "pass" and found:
                    row = {"library": name, "system": system, "run": measured["run"], **found}
                    lines.append(json.dumps(row, ensure_ascii=False))
    (HERE / "measured.json").write_text("[\n" + ",\n".join(lines) + "\n]\n", encoding="utf-8")
    print(f"{len(lines)} measurements from {len(runs)} runs")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
