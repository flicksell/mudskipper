"""The settings of site.json, and the two checkouts the site is made from.

  tool   mudskipper: the documents, and the code that reads an entry, a measurement and a `mud` command
  index  the mud index: the libraries, with their versions, notes and example programs (libraries/),
         what its builds measured (measured/), and its own reader (tools/library.py)

MUDSKIPPER and INDEX replace the two paths for one build, SITE_BASE the path the site is served under.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import sys

SITE = Path(__file__).resolve().parent.parent
_file = json.loads((SITE / "site.json").read_text(encoding="utf-8"))

TOOL = (SITE / os.environ.get("MUDSKIPPER", _file["tool"]["path"])).resolve()
INDEX = (SITE / os.environ.get("INDEX", _file["index"]["path"])).resolve()
SITE_URL, TOOL_URL, INDEX_URL = _file["url"], _file["tool"]["url"], _file["index"]["url"]

BASE = os.environ.get("SITE_BASE", _file["base"]).rstrip("/") + "/"
ORIGIN = _file["origin"]
WHOLE = ORIGIN + BASE


def one_tree() -> Path:
    """The two checkouts laid out as the tool's own generator (site/*.py) expects one, which has a
    copy of the index in index/. Its modules are copied, because each takes the folder above
    itself for the root; all else is linked."""
    tree = SITE / ".data" / "tree"
    if tree.exists():
        shutil.rmtree(tree)
    (tree / "site").mkdir(parents=True)
    for name in ("build.py", "libraries.py", "status.py"):
        shutil.copyfile(TOOL / "site" / name, tree / "site" / name)
    (tree / "index").symlink_to(INDEX)
    for name in ("src", "docs", "examples", "corpus", "README.md"):
        (tree / name).symlink_to(TOOL / name)
    return tree


for what, where in {"mudskipper": TOOL / "docs", "the mud index": INDEX / "libraries", "what its builds measured": INDEX / "measured" / "results.json"}.items():
    if not where.exists():
        raise SystemExit(f"error: {where} is not there, where {what} should be: see site.json, MUDSKIPPER and INDEX")
sys.path[:0] = [str(one_tree() / "site"), str(INDEX / "tools")]
