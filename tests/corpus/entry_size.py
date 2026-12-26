#!/usr/bin/env python3
"""How much a library of the index says: lines of its library.toml and of the source.toml of its
newest version together, by build kind; and lines of the source.toml alone, which is what another
version costs.

A line is a line of a file that is neither blank nor only a comment. Each line belongs to the key it
sets: a top-level key, a continuation line of that key's multi-line value, or a `[table]` header
and the lines under it (`[options]` belongs to `options`).

    python3 tests/corpus/entry_size.py [--index index] [--json]
"""

from __future__ import annotations

import argparse
import json
import re
import statistics
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "index" / "tools"))

import library  # noqa: E402

IDENTITY = {"name", "version", *library.ABOUT}
SOURCE = {"git", "tag", "rev", "branch", "url", "sha256"}
OTHER_URLS = {"repositories"}

KEY_RE = re.compile(r'^\s*("[^"]*"|[A-Za-z0-9_.-]+)\s*=')
TABLE_RE = re.compile(r"^\s*\[+\s*([A-Za-z0-9_.-]+)")
STRING_RE = re.compile(r'"(?:[^"\\]|\\.)*"|\'[^\']*\'')


def depth_change(line: str) -> int:
    code = STRING_RE.sub("", line).split("#", 1)[0]
    return code.count("[") + code.count("{") - code.count("]") - code.count("}")


def lines_by_key(text: str) -> dict[str, int]:
    """Lines of an entry per top-level key."""
    counts: dict[str, int] = {}
    table: str | None = None
    key: str | None = None
    depth = 0
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        if depth > 0 and key is not None:
            owner = key
        elif (match := TABLE_RE.match(line)) and not KEY_RE.match(line):
            table = match.group(1).split(".")[0]
            owner = key = table
            counts[owner] = counts.get(owner, 0) + 1
            continue
        elif table is not None:
            owner = table
        elif match := KEY_RE.match(line):
            owner = key = match.group(1).strip('"')
        else:
            owner = key or "?"
        counts[owner] = counts.get(owner, 0) + 1
        depth = max(0, depth + depth_change(line))
    return counts


def measure(index: Path) -> list[dict]:
    rows = []
    for found in library.load_index(index).values():
        common = lines_by_key((found.folder / "library.toml").read_text(encoding="utf-8"))
        own = lines_by_key((found.newest.folder / "source.toml").read_text(encoding="utf-8"))
        counts = {key: common.get(key, 0) + own.get(key, 0) for key in common.keys() | own.keys()}
        rows.append(
            {
                "name": found.name,
                "build": found.newest.entry.get("build", "cmake"),
                "lines": sum(counts.values()),
                "version_lines": sum(own.values()),
                "beyond_source": sum(n for k, n in counts.items() if k not in IDENTITY | SOURCE),
                "settings": sum(n for k, n in counts.items() if k not in IDENTITY | SOURCE | OTHER_URLS),
                "keys": dict(sorted(counts.items())),
            }
        )
    return rows


def summary(values: list[int]) -> str:
    ninety = sorted(values)[int(len(values) * 0.9)]
    return f"{statistics.mean(values):.1f} / {statistics.median(values):g} / {ninety} / {max(values)}"


def render(rows: list[dict]) -> str:
    out = [
        "| Build | Libraries | Lines | Of these, for a version | Beyond description and source | Of those, none | "
        "Settings (without `repositories`) | Of those, none |",
        "|---|---:|---|---|---|---:|---|---:|",
    ]
    for kind in ["cmake", "sources", "autotools", "meson", "commands", "all"]:
        group = [r for r in rows if kind == "all" or r["build"] == kind]
        if not group:
            continue
        beyond = [r["beyond_source"] for r in group]
        settings = [r["settings"] for r in group]
        out.append(
            f"| {kind} | {len(group)} | {summary([r['lines'] for r in group])} | "
            f"{summary([r['version_lines'] for r in group])} | "
            f"{summary(beyond)} | {sum(1 for v in beyond if v == 0)} | "
            f"{summary(settings)} | {sum(1 for v in settings if v == 0)} |"
        )
    out.append("")
    out.append("Lines are mean / median / 90th percentile / max per library.")
    out.append("")
    keys: dict[str, list[int]] = {}
    for r in rows:
        for k, n in r["keys"].items():
            if k not in IDENTITY | SOURCE:
                keys.setdefault(k, []).append(n)
    out.append("| Key | Libraries that set it | Lines in all |")
    out.append("|---|---:|---:|")
    for k, ns in sorted(keys.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        out.append(f"| `{k}` | {len(ns)} | {sum(ns)} |")
    return "\n".join(out) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--index", type=Path, default=REPO_ROOT / "index")
    parser.add_argument("--json", action="store_true", help="Print every library's counts as JSON.")
    args = parser.parse_args()
    rows = measure(args.index)
    sys.stdout.write(json.dumps(rows, indent=2) + "\n" if args.json else render(rows))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
