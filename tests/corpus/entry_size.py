#!/usr/bin/env python3
"""How much an index entry says: lines per entry of registry/, by build kind.

A line is a line of the file that is neither blank nor only a comment. Each line belongs to
the key it sets: a top-level key, a continuation line of that key's multi-line value, or a
`[table]` header and the lines under it (`[options]` belongs to `options`).

    python3 tests/corpus/entry_size.py [--registry registry] [--json]
"""

from __future__ import annotations

import argparse
import json
import re
import statistics
import sys
from pathlib import Path

try:
    import tomllib
except ImportError as exc:
    sys.stderr.write(f"error: Python 3.11+ with tomllib is required ({exc})\n")
    raise SystemExit(1)

REPO_ROOT = Path(__file__).resolve().parents[2]
IDENTITY = {"name", "version"}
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


def measure(registry: Path) -> list[dict]:
    rows = []
    for path in sorted(registry.glob("*.toml")):
        text = path.read_text(encoding="utf-8")
        entry = tomllib.loads(text)
        counts = lines_by_key(text)
        total = sum(counts.values())
        beyond_source = sum(n for k, n in counts.items() if k not in IDENTITY | SOURCE)
        settings = sum(n for k, n in counts.items() if k not in IDENTITY | SOURCE | OTHER_URLS)
        rows.append(
            {
                "name": entry["name"],
                "build": entry.get("build", "cmake"),
                "lines": total,
                "beyond_source": beyond_source,
                "settings": settings,
                "keys": {k: n for k, n in sorted(counts.items())},
            }
        )
    return rows


def summary(values: list[int]) -> str:
    ninety = sorted(values)[int(len(values) * 0.9)]
    return f"{statistics.mean(values):.1f} / {statistics.median(values):g} / {ninety} / {max(values)}"


def render(rows: list[dict]) -> str:
    out = [
        "| Build | Entries | Lines | Beyond name, version, source | Of those, none | "
        "Settings (without `repositories`) | Of those, none |",
        "|---|---:|---|---|---:|---|---:|",
    ]
    for kind in ["cmake", "sources", "autotools", "meson", "commands", "all"]:
        group = [r for r in rows if kind == "all" or r["build"] == kind]
        if not group:
            continue
        beyond = [r["beyond_source"] for r in group]
        settings = [r["settings"] for r in group]
        out.append(
            f"| {kind} | {len(group)} | {summary([r['lines'] for r in group])} | "
            f"{summary(beyond)} | {sum(1 for v in beyond if v == 0)} | "
            f"{summary(settings)} | {sum(1 for v in settings if v == 0)} |"
        )
    out.append("")
    out.append("Lines are mean / median / 90th percentile / max per entry.")
    out.append("")
    keys: dict[str, list[int]] = {}
    for r in rows:
        for k, n in r["keys"].items():
            if k not in IDENTITY | SOURCE:
                keys.setdefault(k, []).append(n)
    out.append("| Key | Entries that set it | Lines in all entries |")
    out.append("|---|---:|---:|")
    for k, ns in sorted(keys.items(), key=lambda kv: (-len(kv[1]), kv[0])):
        out.append(f"| `{k}` | {len(ns)} | {sum(ns)} |")
    return "\n".join(out) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--registry", type=Path, default=REPO_ROOT / "registry")
    parser.add_argument("--json", action="store_true", help="Print every entry's counts as JSON.")
    args = parser.parse_args()
    rows = measure(args.registry)
    sys.stdout.write(json.dumps(rows, indent=2) + "\n" if args.json else render(rows))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
