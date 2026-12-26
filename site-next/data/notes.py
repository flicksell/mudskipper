"""Reads a notes file: what a person knows of a library and nothing can measure.

A notes file is Markdown beside the recipe, `registry/<name>.md`. Every part is optional:

  ---
  description: one line
  licence: SPDX expression
  categories: Networking, Web
  apt: uuid-dev
  ---

  ## Use it
  ## What you get
  ## If you need more     a table: For, Add, Set, and optionally Built and Note
  ## Platforms
  ## Warnings

The files are in notes/ until the index has a place for them.
"""

from __future__ import annotations

from pathlib import Path
import json
import re
import tomllib
from typing import Any

FIELDS = {"description", "licence", "categories", "homepage", "documentation", "withdrawn"}
INSTALLERS = ("apt", "dnf", "pacman", "brew", "winget", "pip")
CATEGORIES = [
    "Audio", "Compression", "Concurrency", "Cryptography", "Databases", "Game development", "Graphics", "Images", "Logging",
    "Math", "Networking", "Scripting", "Serialization", "Testing", "Text and formats", "User interface", "Utilities", "Web",
]
DESCRIPTION_LENGTH = 95
SECTIONS = {"Use it": "use", "What you get": "defaults", "If you need more": "needs", "Platforms": "platforms", "Warnings": "warnings"}
SYSTEMS = {"linux", "macos", "windows"}
# What a dependency's table in mud.toml may hold besides `options` (docs/manifest.md).
SETTINGS = {"deps", "targets", "components", "cpp", "trim", "subdir", "submodules"}


class NotesError(ValueError):
    pass


def split_row(line: str) -> list[str]:
    return [cell.strip().replace("\\|", "|") for cell in re.split(r"(?<!\\)\|", line.strip().strip("|"))]


def parse_set(cell: str, library: str) -> list[dict[str, Any]]:
    """`KEY = value` is an option of the library and `targets = [...]` a setting of it.
    `windows.KEY = value` is for that system only, and `other.KEY = value` is an option of
    another library, which goes under [overrides]."""
    settings = []
    for code in re.findall(r"`([^`]+)`", cell):
        found = re.fullmatch(r"(?:([a-z0-9][a-z0-9_+-]*)\.)?([A-Za-z_][\w.-]*) = (.+)", code)
        if not found:
            raise NotesError(f"`{code}` is not `KEY = value`")
        owner, key, value = found.groups()
        try:
            tomllib.loads(f"value = {value}")
        except tomllib.TOMLDecodeError as exc:
            raise NotesError(f"`{code}`: {exc}") from exc
        system = owner if owner in SYSTEMS else None
        settings.append(
            {
                "library": library if system or not owner else owner,
                "system": system,
                "key": key,
                "value": value,
                "option": key not in SETTINGS,
            }
        )
    return settings


def parse_needs(text: str, library: str) -> tuple[list[dict[str, Any]], str]:
    """The table's rows, and the prose around the table."""
    lines = text.splitlines()
    table = [i for i, line in enumerate(lines) if line.lstrip().startswith("|")]
    if len(table) < 3:
        raise NotesError("`If you need more` has no table")
    first, last = table[0], next((i for i in range(table[0], len(lines)) if i not in table), len(lines))
    header = split_row(lines[first])
    if header[:3] != ["For", "Add", "Set"] or set(header[3:]) - {"Built", "Note"}:
        raise NotesError("the table's columns are For, Add, Set, and optionally Built and Note")
    rows = []
    for line in lines[first + 2:last]:
        row = dict(zip(header, split_row(line), strict=True))
        rows.append(
            {
                "for": row["For"],
                "add": re.findall(r"[a-z0-9][\w.+-]*", row["Add"]),
                "set": parse_set(row["Set"], library) if row["Set"].startswith("`") else [],
                "setText": "" if row["Set"].startswith("`") else row["Set"],
                "built": row.get("Built", ""),
                "note": row.get("Note", ""),
            }
        )
    return rows, "\n".join([*lines[:first], *lines[last:]]).strip()


def read_notes(path: Path) -> dict[str, Any]:
    text = path.read_text(encoding="utf-8")
    library = path.stem
    found = re.match(r"---\n(.*?)\n?---\n?(.*)\Z", text, re.S)
    if not found:
        raise NotesError(f"{path.name}: does not begin with a `---` block")
    fields: dict[str, str] = {}
    for line in found.group(1).splitlines():
        key, colon, value = line.partition(": ")
        if not colon or key not in FIELDS | set(INSTALLERS) or not value.strip():
            raise NotesError(f"{path.name}: cannot read `{line}`")
        # Quoted where YAML, which GitHub reads the block as, needs it.
        fields[key] = json.loads(value) if value.startswith('"') else value.strip()
    notes: dict[str, Any] = {
        **{k: v for k, v in fields.items() if k in FIELDS},
        "install": {k: fields[k] for k in INSTALLERS if k in fields},
    }
    if "categories" in notes:
        notes["categories"] = [c.strip() for c in notes["categories"].split(",")]
        unknown = set(notes["categories"]) - set(CATEGORIES)
        if unknown:
            raise NotesError(f"{path.name}: no category {', '.join(sorted(unknown))}: {', '.join(CATEGORIES)}")
    if len(notes.get("description", "")) > DESCRIPTION_LENGTH:
        raise NotesError(f"{path.name}: the description is longer than {DESCRIPTION_LENGTH} characters")
    parts = re.split(r"^## (.+)$", found.group(2), flags=re.M)
    if parts[0].strip():
        raise NotesError(f"{path.name}: text before the first `##` heading")
    for heading, body in zip(parts[1::2], parts[2::2]):
        if heading.strip() not in SECTIONS:
            raise NotesError(f"{path.name}: unknown section `{heading.strip()}`: {', '.join(SECTIONS)}")
        key = SECTIONS[heading.strip()]
        try:
            if key == "needs":
                notes["needs"], notes["needsText"] = parse_needs(body, library)
            else:
                notes[key] = body.strip()
        except (NotesError, ValueError) as exc:
            raise NotesError(f"{path.name}: {exc}") from exc
    return notes
