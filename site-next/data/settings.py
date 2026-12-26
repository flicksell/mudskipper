"""The settings of site.json, each of which an environment variable can replace for one build."""

from __future__ import annotations

import json
import os
from pathlib import Path
import sys

SITE = Path(__file__).resolve().parent.parent
_file = json.loads((SITE / "site.json").read_text(encoding="utf-8"))

# The checkout of mudskipper everything is read from: the documents, the index and what was measured.
MUDSKIPPER = (SITE / os.environ.get("MUDSKIPPER", _file["mudskipper"])).resolve()
BASE = os.environ.get("SITE_BASE", _file["base"]).rstrip("/") + "/"
WHOLE = _file["origin"] + BASE
NOTES_URL = _file["notes"]

if not (MUDSKIPPER / "registry").is_dir():
    raise SystemExit(f"error: {MUDSKIPPER} is no checkout of mudskipper: set `mudskipper` in site.json, or MUDSKIPPER")
# Its own generator knows how to read an entry, a measurement and a `mud` command.
sys.path.insert(0, str(MUDSKIPPER / "site"))
