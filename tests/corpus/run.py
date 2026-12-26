#!/usr/bin/env python3
"""Library corpus runner: how many libraries of the index build and run with the `mud` built here.

  tests/corpus/run.py --mud build/mud [--top 50 | --only zlib,fmt | --all] [--bare] [--shard I/N] [--out <folder>]

This is the index's own runner (index/tools/corpus.py), with the index in index/ and one selection
more: --top takes the libraries of ranks 1 to N of corpus/libraries.toml, the most-used ones first.
Without a selection that is --top 50.
"""

from __future__ import annotations

import sys
import tomllib
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "index" / "tools"))

import corpus  # noqa: E402
from corpus import is_platform_library  # noqa: E402, F401  (compare.py takes it from here)


def ranked(top: int) -> list[str]:
    """The libraries of ranks 1 to `top` that the index has."""
    listed = tomllib.loads((REPO_ROOT / "corpus" / "libraries.toml").read_text(encoding="utf-8"))["library"]
    index = corpus.load_packages(REPO_ROOT / "index")
    return [lib["name"] for lib in listed if int(lib["rank"]) <= top and lib["name"] in index]


def main(argv: list[str]) -> int:
    top = 50
    if "--top" in argv:
        at = argv.index("--top")
        top = int(argv[at + 1])
        argv = argv[:at] + argv[at + 2:]
    elif any(arg.split("=")[0] in ("--only", "--all", "--merge", "-h", "--help") for arg in argv):
        top = 0
    return corpus.main([*argv, *(["--only", ",".join(ranked(top))] if top else [])])


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
