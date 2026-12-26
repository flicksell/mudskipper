"""What the index's builds measured (index/measured/results.json, written there by the index's own
workflows), and what a measurement is of."""

from __future__ import annotations

import json
from pathlib import Path
import sys
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
INDEX = REPO_ROOT / "index"
sys.path.insert(0, str(INDEX / "tools"))

import library  # noqa: E402  (the index's own reader)
from library import digest  # noqa: E402, F401

SYSTEMS = library.SYSTEMS


def load_tree(root: Path) -> dict[str, tuple[dict[str, Any], tuple[str, str] | None]]:
    """The newest version of each library of a checkout, by name: its entry, and the main file of
    its example with its text."""
    return {name: (found.newest.entry, library.program(found.newest.example))
            for name, found in library.load_index(root / "index").items()}


def load_status() -> dict[str, Any]:
    """`runs` by id, and `libraries`: name -> version -> system -> measurement."""
    return json.loads((INDEX / "measured" / "results.json").read_text(encoding="utf-8"))
