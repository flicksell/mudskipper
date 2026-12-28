#!/usr/bin/env python3
"""Is a library of the index that was built against a platform package taken for a mixture when a
project moves it to mud? For each entry: `mud add` in an open project that has no lookup of its
own, and `mud build`, whose configure loads the entry as every project's does. Linux, for a
GitHub runner: it builds the index.

    python3 tests/sweep/platform_pairs.py --mud mud-bin/mud --work /s/p --out out --shard 1/3

Writes out/pairs-<shard>.json, with the files outside the store that each entry's CMake files name,
and out/pairs-<shard>.md: the entries that name one, and those that do not build here.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import tomllib
from pathlib import Path

LIBRARIES = Path(__file__).resolve().parents[2] / "index" / "libraries"
# Hours of building, for packages that others here stand for.
LARGE = {"arrow", "folly", "grpc", "opencv", "qt", "qt5compat", "qtdeclarative", "qtimageformats",
         "qtmultimedia", "qtshadertools", "qtsvg", "qttools", "qtwebsockets", "tesseract"}
ABSOLUTE = re.compile(r"(?<![\w$}])(/(?:usr|lib|lib64|etc|opt)/[^\s\";$<>)]+)")


def entries() -> list[str]:
    names = []
    for file in sorted(LIBRARIES.glob("*/library.toml")):
        if file.parent.name in LARGE:
            continue
        systems = tomllib.loads(file.read_text(encoding="utf-8")).get("systems")
        if not systems or "linux" in systems:
            names.append(file.parent.name)
    return names


def named(entry: Path) -> list[str]:
    found = set()
    for file in entry.rglob("*.cmake"):
        for line in file.read_text(encoding="utf-8", errors="replace").splitlines():
            if not line.lstrip().startswith("#"):
                found |= set(ABSOLUTE.findall(line))
    return sorted(p for p in found if os.path.exists(p))


def one(name: str, mud: str, work: Path) -> dict:
    project = work / name
    project.mkdir(parents=True, exist_ok=True)
    (project / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.20)\nproject(p C CXX)\nadd_executable(p main.c)\n",
        encoding="utf-8")
    (project / "main.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
    text = ""
    code = 0
    for command in (["add", name], ["build"]):
        try:
            ran = subprocess.run([mud, *command], cwd=project, capture_output=True, text=True,
                                 errors="replace", timeout=1500)
        except subprocess.TimeoutExpired:
            return {"name": name, "builds": False, "error": "took over 25 minutes", "paths": []}
        text += ran.stderr
        code = ran.returncode
        if code != 0:
            break
    store = Path(os.environ["MUD_HOME"]) / "store"
    paths = [p for e in store.glob(f"{name}-*") if re.fullmatch(
        re.escape(name) + "-[0-9a-f]{16}", e.name) for p in named(e)]
    error = " | ".join(line.strip() for line in text.splitlines()
                       if re.match(r"\s*(error|help):", line))
    return {"name": name, "builds": code == 0, "error": error[:500], "paths": sorted(set(paths))}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mud", required=True)
    parser.add_argument("--work", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--shard", default="1/1")
    args = parser.parse_args()
    index, count = map(int, args.shard.split("/"))
    results = []
    for name in entries()[index - 1::count]:
        results.append(one(name, str(Path(args.mud).resolve()), args.work))
        print(json.dumps(results[-1]), flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / f"pairs-{index}.json").write_text(json.dumps(results, indent=1), encoding="utf-8")
    rows = [r for r in results if r["paths"] or not r["builds"]]
    refused = [r["name"] for r in results if "elsewhere" in r["error"] or "outside" in r["error"]]
    text = f"{len(results)} entries, {sum(r['builds'] for r in results)} build; refused as a " \
           f"mixture: {', '.join(refused) or 'none'}\n\n| Entry | Builds | Names | mud says |\n" \
           "|---|---|---|---|\n"
    for r in rows:
        text += f"| {r['name']} | {'yes' if r['builds'] else 'no'} | " \
                f"{' '.join(r['paths'])} | {r['error'].replace('|', '/')} |\n"
    (args.out / f"pairs-{index}.md").write_text(text, encoding="utf-8")
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
