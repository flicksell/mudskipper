"""Reads the libraries of the index: library.toml and the source.toml of each version laid over it.

The rules are those of mud (docs/contracts/index.md in its repository). A name, a title and a
version are what the files say; the name of a folder means nothing here.
"""

from __future__ import annotations

import hashlib
import json
import re
import tomllib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

VERSION = re.compile(r"(\d+(?:\.\d+){0,3})([a-z]?)(?:-([0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*))?")

# What is for the reader and changes no build.
ABOUT = ("title", "description", "licence", "categories", "homepage", "documentation", "install-first")
# What is true of one version, and so an error in library.toml.
OF_VERSION = ("version", "tag", "rev", "url", "sha256", "withdrawn")
# Which number of a library's versions breaks code: how versions are chosen, not how one is built.
BREAKS_AT = "breaks-at"
# A version whose first number is this or higher is a date: 2026.12.8, 20190702.
FIRST_YEAR = 1990
SYSTEMS = ("linux", "macos", "windows")
UNSET = {"unset": True}
# Libraries that upstream releases as one and that build with each other at one version only: the one
# that stands for all, and the key of source or version that tells them, with what it begins with.
TOGETHER = {"qt": ("git", "https://github.com/qt/"), "vulkan-headers": ("tag", "vulkan-sdk-")}


class BadIndex(Exception):
    """A file of the index that cannot be read, with the file and what is wrong."""


@dataclass
class Version:
    folder: Path
    version: str
    entry: dict[str, Any]  # as mud builds it: `name`, `version`, the source and the settings
    about: dict[str, Any]
    withdrawn: str = ""
    notes: str = ""  # the library's, then the version's
    example: Path | None = None  # the version's, else the library's
    main: tuple[str, str] | None = None  # `program` of the example, for a reader that keeps it

    @property
    def prerelease(self) -> bool:
        return "-" in self.version


@dataclass
class Library:
    folder: Path
    name: str
    title: str
    about: dict[str, Any]
    versions: list[Version] = field(default_factory=list)  # oldest first
    breaks_at: int | None = None  # its `breaks-at`

    def fits(self, one: str, other: str) -> bool:
        """Whether two of its versions fit together: neither is a breaking release beside the other."""
        return compatible(one, other, self.breaks_at)

    @property
    def newest(self) -> Version:
        """What `mud add` takes: neither withdrawn nor a pre-release, when there is one."""
        usable = [v for v in self.versions if not v.withdrawn and not v.prerelease]
        return (usable or self.versions)[-1]

    def label(self, version: Version) -> str:
        """What a command line calls a version: the name alone for the newest."""
        return self.name if version is self.newest else f"{self.name}@{version.version}"

    def find(self, version: str) -> Version | None:
        return next((v for v in self.versions if version_key(v.version) == version_key(version)), None)


def version_key(text: str) -> tuple:
    """Orders versions as mud does: the numbers, the letter, then any pre-release before none."""
    match = VERSION.fullmatch(text)
    if not match:
        raise ValueError(f"not a version: {text!r}")
    numbers = [int(part) for part in match[1].split(".")]
    runs = [(0, int(run), "") if run.isdigit() else (1, 0, run) for run in re.findall(r"\d+|[A-Za-z]+", match[3] or "")]
    return (*numbers, *[0] * (4 - len(numbers))), match[2], (match[3] is None, runs)


def breaking_number(version: str) -> int:
    """Which number of a version breaks code when it changes, for a library that does not say it: the
    first that is not 0, and none, 0, of a date."""
    numbers = [int(part) for part in VERSION.fullmatch(version)[1].split(".")]
    if numbers[0] >= FIRST_YEAR:
        return 0
    return next((at for at, number in enumerate(numbers, 1) if number), len(numbers))


def compatible(one: str, other: str, breaks_at: int | None = None) -> bool:
    """Whether code written for one version is expected to work with the other, as mud decides it
    (docs/contracts/index.md, "Which versions fit together"): the numbers are the same up to the one
    whose change breaks. That is number `breaks_at`, the library's `breaks-at`, else the first that is
    not 0; a date breaks nothing by itself. A number that one of the two leaves out is open."""
    left, right = ([int(part) for part in VERSION.fullmatch(text)[1].split(".")] for text in (one, other))
    if breaks_at is None:
        if (left[0] >= FIRST_YEAR) != (right[0] >= FIRST_YEAR):
            return False
        breaks_at = breaking_number(one)
    return all(a == b for a, b in list(zip(left, right))[:breaks_at])


def merge(common: dict[str, Any], own: dict[str, Any], path: tuple[str, ...] = ()) -> dict[str, Any]:
    """`own` laid over `common`: tables key by key, anything else in place of what is there."""
    merged = dict(common)
    request = path[1:] if path and path[0] in SYSTEMS else path  # a system's table has a `vendor` too
    if not path or (len(request) == 2 and request[0] == "vendor"):  # a source is one thing
        for given, others in (("url", ("git", "tag", "rev")), ("git", ("url", "sha256"))):
            if given in own:
                for key in others:
                    merged.pop(key, None)
    for key, value in own.items():
        if value == UNSET and not (len(path) == 2 and path[0] in SYSTEMS and path[1] == "options"):
            if key not in merged:
                raise ValueError(f"`{'.'.join((*path, key))}` is not set in library.toml, so there is nothing to unset")
            del merged[key]
        elif isinstance(value, dict) and value != UNSET:
            below = merged.get(key)
            merged[key] = merge(below if isinstance(below, dict) and below != UNSET else {}, value, (*path, key))
        else:
            merged[key] = value
    return merged


def read_toml(path: Path) -> dict[str, Any]:
    try:
        return tomllib.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, tomllib.TOMLDecodeError) as error:
        raise BadIndex(f"{path}: {error}") from error


def digests(folder: Path) -> dict[str, str]:
    """Each file below a folder, by its path in it, with the SHA-256 of its bytes."""
    files = sorted((p.relative_to(folder).as_posix(), p) for p in folder.rglob("*") if p.is_file())
    return {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in files}


def text_of(path: Path) -> str:
    return path.read_text(encoding="utf-8") if path.is_file() else ""


def load_version(library: Path, common: dict[str, Any], folder: Path) -> Version:
    file = folder / "source.toml"
    own = read_toml(file)
    if BREAKS_AT in own:
        raise BadIndex(f"{file}: `{BREAKS_AT}` is the same for every version: set it in library.toml")
    try:
        version_key(str(own.get("version", "")))
        merged = merge(common, own)
    except ValueError as error:
        raise BadIndex(f"{file}: {error}") from error
    about = {key: merged.pop(key) for key in ABOUT if key in merged}
    withdrawn = str(merged.pop("withdrawn", ""))
    for kind in ("patches", "files"):
        if changes := digests(folder / kind):
            merged[kind] = changes
    notes = "\n\n".join(text.strip() for text in (text_of(library / "notes.md"), text_of(folder / "notes.md")) if text)
    example = next((e for e in (folder / "example", library / "example") if e.is_dir()), None)
    return Version(folder, str(own["version"]), merged, about, withdrawn, notes, example)


def load_library(folder: Path) -> Library:
    common = read_toml(folder / "library.toml")
    name = common.get("name")
    if not isinstance(name, str) or not name:
        raise BadIndex(f"{folder / 'library.toml'}: has no `name`")
    breaks_at = common.pop(BREAKS_AT, None)
    if breaks_at is not None and (type(breaks_at) is not int or not 0 <= breaks_at <= 4):
        raise BadIndex(f"{folder / 'library.toml'}: `{BREAKS_AT}` must be a number from 0 to 4")
    library = Library(folder, name, str(common.get("title", name)), {k: common[k] for k in ABOUT if k in common},
                      breaks_at=breaks_at)
    library.versions = [load_version(folder, common, file.parent) for file in folder.glob("versions/*/source.toml")]
    library.versions.sort(key=lambda version: version_key(version.version))
    if not library.versions:
        raise BadIndex(f"{folder / 'library.toml'}: has no version")
    return library


def load_index(root: Path) -> dict[str, Library]:
    """Every library below `root`/libraries, by the name it gives itself."""
    libraries: dict[str, Library] = {}
    for file in sorted(root.glob("libraries/*/library.toml")):
        library = load_library(file.parent)
        if library.name in libraries:
            raise BadIndex(f"{file}: `{library.name}` is the name of {libraries[library.name].folder} too")
        libraries[library.name] = library
    return dict(sorted(libraries.items()))


def together(index: dict[str, Library], name: str) -> list[str]:
    """The libraries that are released with this one, itself among them, the one that stands for all first."""
    for head, (key, start) in TOGETHER.items():
        members = [n for n, one in index.items() if str(one.newest.entry.get(key, "")).startswith(start)]
        if name in members:
            return sorted(members, key=lambda n: (n != head, n))
    return [name]


def program(example: Path | None) -> tuple[str, str] | None:
    """The main file of an example, as it stands in the project that builds it, and its text. One
    with a CMakeLists.txt is a CMake project of its own."""
    for name, place in (("CMakeLists.txt", "CMakeLists.txt"), ("main.cpp", "src/main.cpp"), ("main.c", "src/main.c")):
        if example is not None and (example / name).is_file():
            return place, (example / name).read_text(encoding="utf-8")
    return None


def example_settings(example: Path | None) -> dict[str, Any]:
    """What an example's example.toml says: `deps`, more libraries it needs; `timeout`, the seconds
    a command may take when the library is slow to build; `target`, what a program links, where
    neither the recipe nor a measurement says it."""
    file = example / "example.toml" if example else None
    return read_toml(file) if file and file.is_file() else {}


def digest(entry: dict[str, Any], main: tuple[str, str] | None, system: str) -> str:
    """Identifies what a measurement on one system is of: the version's source and settings,
    without what it says for the other systems, and the main file of its example."""
    others = set(SYSTEMS) - {system}
    kept = {k: v for k, v in entry.items() if k not in others | {"repositories", "systems", "tag"}}
    if isinstance(kept.get("sources"), dict):
        kept["sources"] = {k: v for k, v in kept["sources"].items() if k not in others}
    return hashlib.sha256(json.dumps([kept, main], sort_keys=True).encode()).hexdigest()[:12]
