#!/usr/bin/env python3
"""Writes data/projects.json: open-source projects built with CMake and with `mud build`, by system.

  python3 data/fetch_projects.py

The builds are runs of mudskipper's workflow sweep.yml (tests/sweep/run.py there), which clones each
project at one version, installs what its own instructions say, and builds it twice: with CMake and
Ninja, then with `mud build` in a clean copy. RUNS are the runs that its docs/notes cite:
like-cmake.md, held-out-2.md, held-out-3.md and measured-2026-12-25.md. Their results are downloaded
with GitHub's `gh`. Of a project built more than once on a system, the last build counts in which
CMake succeeded, and when it never did, the last one: such a build is the only one that compares.
"""

from __future__ import annotations

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib
from typing import Any

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from settings import RUNS_URL, TOOL  # noqa: E402

REPOSITORY = RUNS_URL.removeprefix("https://github.com/").removesuffix("/actions/runs")
RUNS = [
    # like-cmake.md
    51133978392, 51141640799, 51155414687,
    # held-out-2.md
    51180271465, 51180278344, 51180284942, 51203422992, 51203428811,
    # held-out-3.md
    51428759427, 51428766510, 51453957795, 51559661465, 51570722801,
    # measured-2026-12-25.md
    51661574314, 51665108978, 51670902706, 51680961157, 51683663972, 51662990254, 51670188295,
    51678966178, 51681669229, 51686997103,
]
LISTS = ["projects", "held-out", "held-out-2", "held-out-3"]
SYSTEMS = ("linux", "macos", "windows")
# Their default build compiles nothing, as the same notes say: both succeed, and it says little.
EMPTY = {"cgal": SYSTEMS, "clipp": SYSTEMS, "etl": SYSTEMS, "vexcl": SYSTEMS, "pss": ("windows",)}


def gh(*args: str) -> str:
    return subprocess.run(["gh", *args], check=True, capture_output=True, text=True).stdout


def cmake_builds(result: dict[str, Any]) -> bool:
    return (result.get("control") or {}).get("result") == "built"


def outcome(result: dict[str, Any]) -> dict[str, Any]:
    """builds: with both. fails: with CMake only. add: CMake stops, and mud builds it after the adds
    its errors name. only: CMake stops, and mud builds it with nothing added. neither. untried: the
    machine could not be set up."""
    mud = result["status"] == "built"
    if result["class"] == "runner":
        return {"state": "untried"}
    if cmake_builds(result):
        state = {"state": "builds" if mud and result["bare"] else "fails"}
    elif mud:
        state = {"state": "only"} if result["bare"] else {"state": "add", "add": result["adds"]}
    else:
        state = {"state": "neither"}
    if result["system"] in EMPTY.get(result["name"], ()) and state["state"] == "builds":
        state = {"state": "empty"}
    return {**state, "run": result["_run"]}


def main() -> int:
    last: dict[tuple[str, str], dict[str, Any]] = {}
    days = []
    with tempfile.TemporaryDirectory() as folder:
        for run in RUNS:
            gh("run", "download", str(run), "-R", REPOSITORY, "-n", "sweep-results", "-D", f"{folder}/{run}")
            days.append(json.loads(gh("run", "view", str(run), "-R", REPOSITORY, "--json", "createdAt"))["createdAt"][:10])
            found = json.loads(Path(folder, str(run), "results.json").read_text(encoding="utf-8"))
            for result in found if isinstance(found, list) else found["results"]:
                key = result["name"], result["system"]
                if result["status"] != "unsupported" and (key not in last or cmake_builds(result) or not cmake_builds(last[key])):
                    last[key] = {**result, "_run": run}
    rows = []
    for name in LISTS:
        for project in tomllib.loads((TOOL / "tests" / "sweep" / f"{name}.toml").read_text(encoding="utf-8"))["project"]:
            systems = {}
            for system in SYSTEMS:
                result = last.get((project["name"], system))
                systems[system] = outcome(result) if result else {"state": "untried" if system in project["systems"] else "unsupported"}
            version = project.get("tag") or project["rev"][:8]
            rows.append({"name": project["name"], "url": project["repo"].removesuffix(".git"), "version": version,
                         "options": bool(project.get("options")), **systems})
    rows.sort(key=lambda row: row["name"].lower())
    head = f'{{\n "from": "{min(days)}",\n "to": "{max(days)}",\n "projects": [\n  '
    text = head + ",\n  ".join(json.dumps(row, ensure_ascii=False) for row in rows) + "\n ]\n}\n"
    (HERE / "projects.json").write_text(text, encoding="utf-8")
    print(f"{len(rows)} projects")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
