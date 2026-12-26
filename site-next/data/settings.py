"""The settings of site.json, and the two checkouts the site is made from.

  tool   mudskipper: the documents, and the code that reads an entry, a measurement and a `mud` command
  index  the mud index: the entries, the notes on them, their example programs and their measurements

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
REGISTRY, NOTES, CONSUMERS = INDEX / "registry", INDEX / "notes", INDEX / "consumers"
STATUS = INDEX / "status" / "status.json"
RECIPE_URL, NOTES_URL = f"{INDEX_URL}/blob/main/registry", f"{INDEX_URL}/edit/main/notes"

BASE = os.environ.get("SITE_BASE", _file["base"]).rstrip("/") + "/"
ORIGIN = _file["origin"]
WHOLE = ORIGIN + BASE


def one_tree() -> Path:
    """The two checkouts laid out as the tool's own generator (site/*.py) expects one. Its modules
    are copied, because each takes the folder above itself for the root; all else is linked."""
    tree = SITE / ".data" / "tree"
    if tree.exists():
        shutil.rmtree(tree)
    (tree / "site").mkdir(parents=True)
    (tree / "tests" / "corpus").mkdir(parents=True)
    for name in ("build.py", "libraries.py", "status.py"):
        shutil.copyfile(TOOL / "site" / name, tree / "site" / name)
    # It loads the corpus runner by path, to read the example programs.
    shutil.copyfile(TOOL / "tests" / "corpus" / "run.py", tree / "tests" / "corpus" / "run.py")
    for link, target in {
        "site/status.json": STATUS, "registry": REGISTRY, "src": TOOL / "src", "docs": TOOL / "docs",
        "examples": TOOL / "examples", "corpus": TOOL / "corpus", "README.md": TOOL / "README.md",
        "tests/corpus/consumers": CONSUMERS, "tests/corpus/consumers.toml": CONSUMERS / "consumers.toml",
    }.items():
        (tree / link).symlink_to(target)
    return tree


for what, where in {"mudskipper": TOOL / "docs", "the index": REGISTRY, "the example programs": CONSUMERS, "the measurements": STATUS, "the notes": NOTES}.items():
    if not where.exists():
        raise SystemExit(f"error: {where} is not there, where {what} should be: see site.json, MUDSKIPPER and INDEX")
sys.path.insert(0, str(one_tree() / "site"))
