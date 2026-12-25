#!/usr/bin/env python3
"""Builds the site twice, from nothing, and exits with 1 when a file differs.

  python3 checks/reproducible.py
"""

from __future__ import annotations

import hashlib
from pathlib import Path
import subprocess
import tempfile

SITE_NEXT = Path(__file__).resolve().parent.parent


def build(folder: Path) -> dict[str, str]:
    subprocess.run(["npm", "run", "--silent", "data"], cwd=SITE_NEXT, check=True, stdout=subprocess.DEVNULL)
    # --force: without what the build before left in Astro's cache.
    subprocess.run(["npx", "astro", "build", "--force", "--outDir", str(folder)], cwd=SITE_NEXT, check=True, stdout=subprocess.DEVNULL)
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest() for p in folder.rglob("*") if p.is_file()}


def main() -> int:
    with tempfile.TemporaryDirectory() as one, tempfile.TemporaryDirectory() as two:
        first, second = build(Path(one)), build(Path(two))
    differ = sorted(name for name in first.keys() | second.keys() if first.get(name) != second.get(name))
    for name in differ:
        print(f"differs: {name}")
    print(f"{len(first)} files, {len(differ)} differ")
    return 1 if differ or not first else 0


if __name__ == "__main__":
    raise SystemExit(main())
