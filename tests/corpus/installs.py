#!/usr/bin/env python3
"""Writes registry/installs.txt from Library Corpus results (docs/contracts/index.md, "What
entries install").

  installs.py <results.json or folder>... [--table <file>]

Reads every results.json given, or found under a folder given (the shards or the merged results
of a run, of any system), and takes what each store entry of the index's current version
installed: its pkg-config modules and the names directly under its include folder. A row is the
union of what every run given and the row already in the table found for that version; a row of
an entry the index no longer has at that version is dropped. Prints what changed.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import tomllib

REPO_ROOT = Path(__file__).resolve().parents[2]
TABLE = REPO_ROOT / "registry" / "installs.txt"

HEADER = """\
# What each index entry installs that a project may ask for by name: its pkg-config modules
# (pc) and the names directly under its include folder (include), as Library Corpus runs found
# them on any system. mud names the entry for a lookup it answered "not found" by these
# (docs/contracts/index.md, "What entries install"). Written by tests/corpus/installs.py; each
# row names an index entry at its current version.
"""


def index_versions(registry: Path) -> dict[str, str]:
    versions = {}
    for path in sorted(registry.glob("*.toml")):
        with open(path, "rb") as fh:
            versions[path.stem] = str(tomllib.load(fh).get("version", ""))
    return versions


def read_table(path: Path) -> dict[str, tuple[str, dict[str, set[str]]]]:
    """name -> (version, {"pc": modules, "include": names})."""
    rows: dict[str, tuple[str, dict[str, set[str]]]] = {}
    if not path.is_file():
        return rows
    for line in path.read_text(encoding="utf-8").splitlines():
        words = line.split()
        if not words or words[0].startswith("#") or len(words) < 2:
            continue
        names: dict[str, set[str]] = {"pc": set(), "include": set()}
        for word in words[2:]:
            key, _, value = word.partition("=")
            if key in names:
                names[key].update(part for part in value.split(",") if part)
        rows[words[0]] = (words[1], names)
    return rows


def result_files(paths: list[Path]) -> list[Path]:
    files: list[Path] = []
    for path in paths:
        files += sorted(path.rglob("results.json")) if path.is_dir() else [path]
    return files


def plain(name: str) -> bool:
    """A name the table can hold: no space, comma, `=` or `#`."""
    return bool(name) and not any(c.isspace() or c in ",=#" for c in name)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("results", nargs="+", type=Path)
    parser.add_argument("--table", type=Path, default=TABLE)
    args = parser.parse_args(argv)

    versions = index_versions(REPO_ROOT / "registry")
    old = read_table(args.table)
    rows = {name: row for name, row in old.items() if versions.get(name) == row[0]}
    for name in sorted(set(old) - set(rows)):
        print(f"dropped {name} {old[name][0]}: the index has {versions.get(name, 'no such entry')}")

    for file in result_files(args.results):
        data = json.loads(file.read_text(encoding="utf-8"))
        for library in data.get("libraries", []):
            for entry in library.get("entries", []):
                installs = entry.get("installs")
                name, version = entry.get("name"), entry.get("version")
                if not isinstance(installs, dict) or versions.get(name) != version:
                    continue
                names = rows.setdefault(name, (version, {"pc": set(), "include": set()}))[1]
                for key in ("pc", "include"):
                    names[key].update(n for n in installs.get(key, []) if plain(n))

    lines = [HEADER]
    for name in sorted(rows):
        version, names = rows[name]
        words = [name, version]
        words += [f"{key}={','.join(sorted(names[key]))}" for key in ("pc", "include") if names[key]]
        lines.append(" ".join(words) + "\n")
        if name not in old or old[name] != rows[name]:
            print(f"{'added' if name not in old else 'changed'} {name} {version}")
    args.table.write_text("".join(lines), encoding="utf-8", newline="\n")
    missing = sorted(set(versions) - set(rows))
    print(f"{len(rows)} rows; no row for {len(missing)} entries" +
          (f": {', '.join(missing)}" if 0 < len(missing) <= 30 else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
