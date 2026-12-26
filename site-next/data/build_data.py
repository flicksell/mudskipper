#!/usr/bin/env python3
"""Writes what the pages are made from into .data/: one JSON file per library, and the lists.

  python3 data/build_data.py

  .data/libraries/<name>.json   everything the site says of a library; served beside its page
  .data/search.json             the library search's index
  .data/docs.json               the user documents, in the order of the navigation
  .data/landing.json            every number on the landing page
  .data/build.json              the commits it is all made from; served at the root of the site
  .data/llms.txt

Read from the checkouts of data/settings.py: the recipe, what it installs, its example program and
what the builds of the mud index measured (through site/libraries.py), the notes (data/notes.py),
the history of the versions in git, and the files that the other scripts beside this one write.
"""

from __future__ import annotations

from collections import defaultdict
from datetime import UTC, datetime
import json
import os
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
from typing import Any

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from settings import (  # noqa: E402  (first: it finds the checkouts)
    INDEX, INDEX_URL, SITE, SITE_URL, TOOL, TOOL_URL, WHOLE,
)
import library as index_reader  # noqa: E402  (the mud index's own reader)
import build  # noqa: E402  (site/build.py: the list of user documents)
import libraries as lib_site  # noqa: E402
from libraries import BUILD_SYSTEMS, SYSTEM_NAMES, TOOL_SOURCES  # noqa: E402
from notes import NotesError, read_notes  # noqa: E402
from status import REPO_ROOT, SYSTEMS, load_status  # noqa: E402

OUT = SITE / ".data"
# What the machines of the corpus are; the compiler and the image are in status.json, by run.
MACHINES = {"linux": "Ubuntu 24.04, x86-64", "macos": "macOS 15, arm64", "windows": "Windows Server 2025, x86-64"}
LONG_BUILD_SECONDS = 600
LARGE_BUILD_GIB = 5



def copyleft(licence: str) -> bool:
    """Whether every licence one can choose without paying asks something of the whole program."""
    choices = [c for c in licence.split(" OR ") if "commercial" not in c.lower()]
    return bool(licence) and all(re.search(r"\b[AL]?GPL-", c) and " WITH " not in c for c in choices)



def in_our_words(text: str) -> str:
    """Sentences of the tool's own generator, for a reader who has only seen this site."""
    text = re.sub(r"^The index builds it on (.*) only\.$", r"Available on \1 only.", text)
    text = re.sub(r"`corpus-[\w-]+`", "The test program", text)
    text = text.replace("Changed since the last run, in which it worked", "The recipe has changed since the last test, which passed.")
    return text.replace("in the entry", "in the recipe").replace("the entry lists", "the recipe lists")


def run_address(number: str, run: dict[str, Any]) -> str:
    """Where a run of the measurements can be read: one that names no repository is of the tool's."""
    where = f"https://github.com/{run['repository']}" if "repository" in run else TOOL_URL
    return f"{where}/actions/runs/{number}"


def recipe_lines(text: str) -> int:
    """The lines of a TOML file that are neither blank nor only a comment."""
    return sum(1 for line in text.splitlines() if line.strip() and not line.lstrip().startswith("#"))


def rewrite_links(text: str, folder: Path) -> str:
    """The links of a note by their whole address, for whoever reads the JSON; the build shortens
    the pages'. `folder` is the note's, in the mud index: `../<folder>` leads to another library."""

    def rewrite(match: re.Match[str]) -> str:
        target, hash_, anchor = match.group(1).partition("#")
        document = re.fullmatch(rf"{re.escape(TOOL_URL)}/blob/main/docs/([^/]+)\.md", target)
        if document and any(document.group(1) == page[0] for page in build.USER_PAGES):
            return f"]({WHOLE}docs/{document.group(1)}/{hash_}{anchor})"
        if re.match(r"[a-z]+:", target) or not target:
            return match.group(0)
        path = (folder / target).resolve()
        if (path / "library.toml").is_file():
            return f"]({WHOLE}lib/{index_reader.read_toml(path / 'library.toml')['name']}/)"
        if not path.is_relative_to(INDEX) or not path.exists():
            raise SystemExit(f"error: {folder.relative_to(INDEX)}/notes.md: broken link `{match.group(1)}`")
        return f"]({index_address(path)}{hash_}{anchor})"

    return re.sub(r"\]\(([^)\s]+)\)", rewrite, text)


def index_address(path: Path, how: str = "") -> str:
    """Where a file or folder of the mud index is on GitHub."""
    path = path.resolve()
    return f"{INDEX_URL}/{how or ('tree' if path.is_dir() else 'blob')}/main/{path.relative_to(INDEX).as_posix()}"


def version_days(names: dict[str, str]) -> dict[tuple[str, str], str]:
    """The day each version of a library came into the index, by its git history: from the
    source.toml that says it, or before that from the library's one file in registry/. `names` has
    a library's name by its folder. Empty in a checkout without its history, where the pages leave
    the days out."""
    def git(*args: str) -> str:
        return subprocess.run(["git", *args], cwd=INDEX, check=True, capture_output=True, text=True).stdout

    if git("rev-parse", "--is-shallow-repository").strip() == "true":
        return {}
    days: dict[tuple[str, str], str] = {}
    day = name = ""
    for line in git("log", "-p", "--no-renames", "--reverse", "--format=@@@ %cs", "--", "registry", "libraries").splitlines():
        if line.startswith("@@@ "):
            day = line[4:]
        elif line.startswith("+++ "):
            parts = line.removeprefix("+++ b/").split("/")
            name = names.get(parts[1], "") if parts[0] == "libraries" else Path(parts[-1]).stem
        elif (found := re.fullmatch(r'\+version = "([^"]+)".*', line)) and name:
            days.setdefault((name, found.group(1)), day)
    return days


def dependency_line(lib: dict[str, Any], settings: list[dict[str, Any]]) -> str:
    """What mud.toml says of a library with these settings, and of others they concern."""
    blocks: dict[str, list[str]] = {}
    groups: dict[tuple[str, str | None], list[dict[str, Any]]] = defaultdict(list)
    for setting in settings:
        groups[setting["library"], setting["system"]].append(setting)
    for (library, system), those in groups.items():
        options = ", ".join(f"{s['key']} = {s['value']}" for s in those if s["option"])
        parts = [f"{s['key']} = {s['value']}" for s in those if not s["option"]]
        if options:
            parts.append(f"options = {{ {options} }}")
        key = lib_site.toml_key(library)
        if system:
            blocks.setdefault("[dependencies]", []).append(f'{key}.version = "{lib["version"]}"')
            blocks[f"[dependencies.{key}.{system}]"] = parts
        elif library == lib["name"]:
            parts.insert(0, f'version = "{lib["version"]}"')
            blocks.setdefault("[dependencies]", []).append(f"{key} = {{ {', '.join(parts)} }}")
        else:
            blocks.setdefault("[overrides]", []).append(f"{key} = {{ {', '.join(parts)} }}")
    return "\n\n".join("\n".join([table, *dict.fromkeys(lines)]) for table, lines in blocks.items())


# The order of the documents. A page of the tool's own list that is not here yet goes into its
# "Guides" or "Reference", or after the rest.
NAVIGATION = [
    ("Start here", ["index", "getting-started", "examples"]),
    ("Guides", ["new-project", "adopting", "dependencies", "adding-libraries", "workspaces", "cross-platform", "continuous-integration", "troubleshooting"]),
    ("Reference", ["manifest", "commands", "environment", "lockfile", "contributing-to-index", "platforms", "compilers"]),
    ("", ["how-it-works", "limits", "for-contributors"]),
]


def navigation() -> list[dict[str, str]]:
    pages = {slug: {"slug": slug, "title": title, "description": about, "group": group} for slug, title, about, group in build.USER_PAGES}
    rows = []
    for group, slugs in NAVIGATION:
        placed = {slug for _, other in NAVIGATION for slug in other}
        late = [s for s, p in pages.items() if s not in placed and (p["group"] == group or not group and p["group"] not in ("Guides", "Reference"))]
        rows += [{**pages[slug], "group": group} for slug in [*slugs, *late] if slug in pages]
    return rows


class Registry:
    def __init__(self) -> None:
        self.libraries = {lib["name"]: lib for lib in lib_site.load_libraries()}
        for lib in self.libraries.values():
            newest = next(v for v in lib["versions"] if v.version == lib["version"])
            lib |= {"versions_newest": newest, "folder": newest.folder.parent.parent.resolve()}
        self.upstream = json.loads((HERE / "upstream.json").read_text(encoding="utf-8"))
        status = load_status()
        self.runs = status["runs"]
        self.status = status["libraries"]
        folders = {found.folder.name: name for name, found in index_reader.load_index(INDEX).items()}
        self.days = version_days(folders)
        # Of the newest version: the library's note, and after it the version's own.
        self.notes: dict[str, dict[str, Any]] = {}
        for name, lib in self.libraries.items():
            try:
                self.notes[name] = read_notes(rewrite_links(lib["versions_newest"].notes, lib["folder"]), name)
            except NotesError as exc:
                raise SystemExit(f"error: {lib['folder'].relative_to(INDEX)}/notes.md: {exc}") from exc
        # The names a lookup can use, for what a library asked for and did not get.
        self.by_name = {}
        for name, lib in self.libraries.items():
            for known in [name, *lib["entry"].get("find", [])]:
                self.by_name[known.lower()] = name
        self.used_by: dict[str, set[str]] = defaultdict(set)
        for name in self.libraries:
            for used in self.direct(name):
                self.used_by[used].add(name)

    def measured(self, name: str, system: str) -> dict[str, Any]:
        """What a build that passed was seen to do. Of an entry that changed since, nothing."""
        lib = self.libraries[name]
        return self.status[name][lib["version"]][system] if lib["systems"][system]["state"] == "pass" else {}

    def direct(self, name: str, system: str | None = None) -> set[str]:
        """The libraries it was built with, or that its recipe names."""
        lib = self.libraries[name]
        found: set[str] = set()
        for each in [system] if system else SYSTEMS:
            settings = lib_site.on_system(lib["entry"], each)
            # A build that failed also says what it was made with; one of an older recipe does not.
            if lib["systems"][each]["state"] in ("pass", "fail"):
                found |= set(self.status[name][lib["version"]][each].get("deps", []))
            for table in (settings, settings.get("sources", {}), settings.get("commands", {})):
                found |= set(table.get("deps", []))
        return found & set(self.libraries)

    def closure(self, name: str, system: str) -> set[str]:
        found: set[str] = set()
        todo = [name]
        while todo:
            for used in self.direct(todo.pop(), system) - found:
                found.add(used)
                todo.append(used)
        return found

    def states(self, name: str) -> dict[str, str]:
        return {s: self.libraries[name]["systems"][s]["state"] for s in SYSTEMS}

    # -- the parts of a library's JSON ------------------------------------

    def built(self, name: str, need: dict[str, Any]) -> dict[str, Any] | None:
        """Whether the mud index has built the row's combination. Computed, never claimed by a
        notes file, which can only link to an example that is built."""
        if need["built"]:
            label, url = re.fullmatch(r"\[([^\]]+)\]\(([^)]+)\)", need["built"]).groups()
            return {"state": "example", "label": label, "url": url}
        if not need["add"]:
            if not need["set"]:
                return None
            return {"state": "same" if all(not s["option"] for s in need["set"]) else "no"}
        if need["set"]:
            return {"state": "no"}
        passing, failing = set(SYSTEMS), set()
        for added in need["add"]:
            together = {s for s in SYSTEMS if name in self.closure(added, s) or added in self.closure(name, s)}
            states = self.states(added)
            passing &= {s for s in together if states[s] == "pass" and self.states(name)[s] == "pass"}
            failing |= {s for s in together if states[s] == "fail"}
        if passing:
            return {"state": "yes", "systems": [s for s in SYSTEMS if s in passing]}
        return {"state": "fails" if failing else "no"}

    def needs(self, name: str) -> list[dict[str, Any]]:
        rows = []
        for need in self.notes.get(name, {}).get("needs", []):
            for added in need["add"]:
                if added not in self.libraries:
                    raise SystemExit(f"error: the note on {name}: the mud index has no `{added}`")
            rows.append(
                {
                    "for": need["for"],
                    "add": need["add"],
                    "set": [{k: v for k, v in s.items() if v is not None} for s in need["set"]],
                    "setText": need["setText"],
                    "manifest": dependency_line(self.libraries[name], need["set"]) if need["set"] else "",
                    "note": need["note"],
                    "built": self.built(name, need),
                }
            )
        return rows

    def optional(self, name: str) -> list[dict[str, Any]]:
        """What its build asked for, did without, and would use: by the mud index's name where
        there is one."""
        asked: dict[str, list[str]] = defaultdict(list)
        for system in SYSTEMS:
            for wanted in self.measured(name, system).get("not_found", []):
                if not wanted.startswith("Wrap"):  # Qt's own modules around a name it also asks for
                    asked[wanted].append(system)
        found: dict[str, dict[str, Any]] = {}
        for wanted, systems in asked.items():
            library = self.by_name.get(wanted.lower())
            if library != name:
                row = found.setdefault(library or wanted, {"name": wanted, "library": library, "systems": []})
                row["systems"] = [s for s in SYSTEMS if s in row["systems"] or s in systems]
        return sorted(found.values(), key=lambda r: (r["library"] is None, r["name"].lower()))

    def options(self, lib: dict[str, Any]) -> list[dict[str, str]]:
        rows = []
        for system in ("", *SYSTEMS):
            table = lib["entry"].get(system, {}) if system else lib["entry"]
            prefix = f"{system}." if system else ""
            shared = lib["comments"].get(f"{prefix}options", "")
            for key, value in table.get("options", {}).items():
                shown = "not set" if value == {"unset": True} else {True: "ON", False: "OFF"}[value] if isinstance(value, bool) else str(value)
                rows.append({"name": key, "value": shown, "system": system, "why": lib["comments"].get(f"{prefix}options.{key}", shared)})
        return rows

    def seen(self, name: str, key: str) -> dict[str, list[str]]:
        """The programs or libraries of the machine its build found, by system."""
        rows = {s: [re.sub(r"\.(a|so|tbd)[\d.]*$", "", f) for f in self.measured(name, s).get(key, [])] for s in SYSTEMS}
        return {s: list(dict.fromkeys(f for f in files if "msys2" not in f)) for s, files in rows.items() if files}

    def programs(self, lib: dict[str, Any]) -> list[dict[str, Any]]:
        """The programs a `commands` recipe runs, which mud does not install."""
        rows = []
        for system in lib["entry"].get("systems", SYSTEMS):
            settings = lib_site.on_system(lib["entry"], system)
            if settings.get("build") in ("commands", *BUILD_SYSTEMS):
                tools = [*BUILD_SYSTEMS.get(settings["build"], []), *settings.get("commands", {}).get("tools", [])]
                rows.append({"system": system, "programs": [{"name": t, "from": TOOL_SOURCES.get((system, t), "")} for t in tools]})
        return rows

    def platforms(self, lib: dict[str, Any]) -> list[dict[str, Any]]:
        rows = []
        for system in SYSTEMS:
            said = lib["systems"][system]
            row = {
                "system": system, "name": SYSTEM_NAMES[system], "machine": MACHINES[system],
                "state": said["state"], "detail": in_our_words(said["detail"]),
            }
            if "run" in said:
                machine = self.runs[said["run"]].get(system, {})
                row |= {
                    "date": said["date"], "run": run_address(said["run"], self.runs[said["run"]]),
                    "compiler": compiler_name(machine.get("compiler", "")), "image": machine.get("image", ""),
                }
            found = self.measured(lib["name"], system)
            built = found.get("built", [lib["name"]])
            # Of a library that was in the store already, the time says nothing.
            if "seconds" in found and lib["name"] in built:
                row |= {"seconds": round(found["seconds"]), "builtWith": [b for b in built if b != lib["name"]]}
                if "disk_gib" in found:
                    row |= dict(zip(("diskGib", "storeGib"), found["disk_gib"]))
            rows.append(row)
        return rows

    def versions(self, lib: dict[str, Any]) -> list[dict[str, Any]]:
        """Every version there is, the one `mud add` takes first and the others from the newest down.
        What only one version has is said with it: its note, its example, what is changed in its source."""
        name = lib["name"]
        rows = []
        for version in reversed(lib["versions"]):
            newest = version is lib["versions_newest"]
            program = index_reader.program(version.example)
            states = {}
            for system in SYSTEMS:
                said = lib_site.support(version.entry, program, {"runs": self.runs, "libraries": self.status}, system)
                states[system] = {"name": SYSTEM_NAMES[system], "state": said["state"], "detail": in_our_words(said["detail"])}
                if "run" in said:
                    states[system] |= {"date": said["date"], "run": run_address(said["run"], self.runs[said["run"]])}
            own_note = index_reader.text_of(version.folder / "notes.md").strip()
            own_example = version.example if version.example and version.example.parent == version.folder else None
            rows.append(
                {
                    "version": version.version, "added": self.days.get((name, version.version)), "current": newest,
                    "withdrawn": version.withdrawn, "command": f"mud add {name}" + ("" if newest else f"@{version.version}"),
                    "url": index_address(version.folder), "platforms": [{"system": s, **states[s]} for s in SYSTEMS],
                    "notes": rewrite_links(own_note, version.folder.resolve()),
                    "example": self.example_files(own_example, {**lib["program_deps"], name: version.version}) if own_example else [],
                    **{kind: self.changes(version.folder / kind) for kind in ("patches", "files")},
                }
            )
        rows.sort(key=lambda row: not row["current"])
        return rows

    def changes(self, folder: Path) -> list[dict[str, str]]:
        """The patches of a version, or the files laid over its source."""
        files = sorted(p for p in folder.rglob("*") if p.is_file())
        return [{"name": p.relative_to(folder).as_posix(), "url": index_address(p)} for p in files]

    def warnings(self, lib: dict[str, Any], licence: str, archived: bool, platforms: list[dict[str, Any]]) -> list[str]:
        """What the data itself says to warn of."""
        said = []
        fails = [row["name"] for row in platforms if row["state"] == "fail"]
        if fails:
            said.append(f"**Fails on {lib_site.joined(fails)}.** The reason is under Platforms.")
        if archived:
            said.append("**No longer maintained.** Its repository is archived: it gets no fixes.")
        if copyleft(licence) and "warnings" not in self.notes.get(lib["name"], {}):
            said.append(f"**{licence} and static linking.** `mud` links every library into your program. Read what this licence asks of a program that contains the library before you distribute one.")
        slow = [r for r in platforms if r.get("seconds", 0) >= LONG_BUILD_SECONDS or r.get("diskGib", 0) >= LARGE_BUILD_GIB]
        if slow:
            each = "; ".join(
                f"{r['name']} {round(r['seconds'] / 60)} minutes" + (f" and {r['diskGib']:.0f} GiB of disk" if r.get("diskGib", 0) >= 1 else "")
                for r in slow
            )
            said.append(f"**The first build is large.** On GitHub's machines: {each}. After that, `mud` reuses it.")
        return said

    def example_files(self, folder: Path, versions: dict[str, str]) -> list[dict[str, str]]:
        """An example as a project: its mud.toml, and the files beside it."""
        path, text = index_reader.program(folder)
        if path == "CMakeLists.txt":
            manifest = (folder / "mud.toml").read_text(encoding="utf-8").strip()
            files = [{"name": path, "lang": "cmake", "text": text.rstrip()}]
            files += [{"name": s.name, "lang": "cpp", "text": s.read_text(encoding="utf-8").rstrip()} for s in sorted(folder.glob("*.cpp"))]
        else:
            manifest = '[package]\nname = "example"\nversion = "0.1.0"'
            files = [{"name": path, "lang": "c" if path.endswith(".c") else "cpp", "text": text.rstrip()}]
        dependencies = "\n".join(f'{lib_site.toml_key(n)} = "{v}"' for n, v in versions.items())
        return [{"name": "mud.toml", "lang": "toml", "text": f"{manifest}\n\n[dependencies]\n{dependencies}"}, *files]

    def example(self, lib: dict[str, Any]) -> dict[str, Any] | None:
        if lib["program"] is None:
            return None
        return {
            "files": self.example_files(lib["example"], lib["program_deps"]), "dependencies": list(lib["program_deps"]),
            "systems": [s for s in SYSTEMS if lib["systems"][s]["state"] == "pass"],
        }

    def library(self, name: str) -> dict[str, Any]:
        lib = self.libraries[name]
        entry, notes, about = lib["entry"], self.notes[name], lib["about"]
        upstream = self.upstream["libraries"].get(name, {})
        links = [{"name": "Source", "url": re.sub(r"\.git$", "", lib["source_url"])}]
        if upstream.get("repository") and upstream["repository"].lower() not in lib["source_url"].lower():
            links.append({"name": "Repository", "url": f"https://github.com/{upstream['repository']}"})
        homepage = about.get("homepage") or upstream.get("homepage", "")
        if homepage and re.match(r"https?://", homepage):
            links.append({"name": "Website", "url": homepage})
        if about.get("documentation"):
            links.append({"name": "Documentation", "url": about["documentation"]})
        licence = about.get("licence", "")
        platforms = self.platforms(lib)
        settings_target = lib["target"]
        cmake = [f"find_package({lib['find_name']} REQUIRED)"]
        if settings_target:
            cmake.append(f"target_link_libraries(your_target PRIVATE {settings_target})")
        git = "git" in entry
        return {
            "name": name,
            "title": lib["title"],
            "folder": lib["folder"].name,
            "version": lib["version"],
            "description": about.get("description", ""),
            "licence": licence,
            "categories": about.get("categories", []),
            "links": links,
            "source": {
                "url": lib["source_url"], "tag": entry.get("tag", ""), "commit": entry.get("rev", ""), "sha256": entry.get("sha256", ""),
            },
            "use": {
                "manifest": f'[dependencies]\n{lib_site.toml_key(name)} = "{lib["version"]}"',
                "cmake": "\n".join(cmake),
                "example": self.example(lib),
                "notes": notes.get("use", ""),
            },
            "names": {
                "find": list(dict.fromkeys([lib["find_name"], *entry.get("find", []), name])),
                "targets": list(dict.fromkeys(t for t in [settings_target, *entry.get("targets", [])] if t)),
                "aliases": entry.get("aliases", {}),
                "components": entry.get("components", []),
                "pkgconfig": lib["pkgconfig"],
                "headers": lib["headers"],
            },
            "defaults": {
                "build": in_our_words(lib_site.build_sentence(entry)),
                "kind": "commands" if lib["build"] in BUILD_SYSTEMS else lib["build"],  # with a build system of its own
                "headerOnly": lib["build"] == "sources" and not entry["sources"].get("files"),
                "trimmed": lib["build"] == "cmake" and entry.get("trim") is not False,
                "options": self.options(lib),
                "optional": self.optional(name),
                "notes": notes.get("defaults", ""),
            },
            "needs": self.needs(name),
            "needsText": notes.get("needsText", ""),
            "platforms": platforms,
            "platformsText": notes.get("platforms", ""),
            "systems": entry.get("systems", list(SYSTEMS)),
            "systemsWhy": lib["comments"].get("systems", ""),
            "machine": {
                "install": about.get("install-first", {}),
                "programs": self.programs(lib),
                # What the corpus saw it use, which includes what it could have done without.
                "ran": self.seen(name, "tools"),
                "libraries": self.seen(name, "system"),
            },
            "versions": self.versions(lib),
            "otherVersion": f'[dependencies]\n{lib_site.toml_key(name)} = {{ git = "{entry["git"]}", tag = "{entry.get("tag") or "v1.2.3"}" }}' if git else "",
            "dependsOn": {s: sorted(self.direct(name, s)) for s in SYSTEMS if s in entry.get("systems", SYSTEMS)},
            "usedBy": sorted(self.used_by[name]),
            "warnings": self.warnings(lib, licence, upstream.get("archived", False), platforms),
            "warningsText": notes.get("warnings", ""),
            "recipe": {
                # library.toml, and the source.toml of the version above.
                "files": [{"name": path.split("/", 2)[2], "text": text, "url": f"{INDEX_URL}/blob/main/{path}"} for path, text in lib["recipe"]],
                "lines": sum(recipe_lines(text) for _, text in lib["recipe"]),
            },
            "improve": index_address(lib["folder"] / ("notes.md" if (lib["folder"] / "notes.md").is_file() else "library.toml"), "edit"),
        }

    def search_record(self, data: dict[str, Any]) -> dict[str, Any]:
        """Short keys: the browser downloads all of these."""
        lib = self.libraries[data["name"]]
        record = lib_site.search_record(lib)
        example = data["use"]["example"]
        included = re.findall(r'#include [<"]([^>"]+)[>"]', "\n".join(f["text"] for f in example["files"])) if example else []
        # An example also includes headers of the standard library.
        headers = [h for h in included if any(h == own or h.startswith(own + "/") for own in lib["headers"])]
        topics = self.upstream["libraries"].get(data["name"], {}).get("topics", [])
        short = {
            "n": data["name"], "a": data["title"] if data["title"] != data["name"] else "", "v": data["version"], "d": data["description"], "c": data["categories"],
            "f": [f for f in record["find"] if f.lower() != data["name"]], "t": record["targets"], "p": record["pkgconfig"],
            "h": list(dict.fromkeys([*headers, *lib["headers"]])), "l": record["libraries"],
            "k": [*topics, *(need["for"] for need in data["needs"])],
            "u": len(data["usedBy"]),
            "s": "".join({"pass": "p", "fail": "f", "na": "n", "unknown": "u"}[record["systems"][s]] for s in SYSTEMS),
        }
        return {k: v for k, v in short.items() if v}


def compiler_name(said: str) -> str:
    """CMake's `GNU 13.3.0` and `AppleClang 17.0.0.17000013` as people write them."""
    names = {"GNU": "GCC", "AppleClang": "Apple Clang"}
    parts = [each.split(" ") for each in said.split(", ") if each]
    return ", ".join(f"{names.get(name, name)} {'.'.join(version.split('.')[:2])}" for name, version in parts)


# The projects the landing page names: well known, and built by both on every system they were tried on.
NAMED = {
    "llama.cpp": "llama.cpp", "dolphin": "Dolphin", "pcsx2": "PCSX2", "openttd": "OpenTTD", "prismlauncher": "Prism Launcher",
    "qgroundcontrol": "QGroundControl", "flameshot": "Flameshot", "mixxx": "Mixxx", "tdlib": "TDLib", "geant4": "Geant4", "itk": "ITK",
    "z3": "Z3", "ninja": "Ninja", "ccache": "ccache", "cppcheck": "Cppcheck",
}


def built_projects() -> dict[str, Any]:
    """The projects of data/projects.json, which data/fetch_projects.py writes: those named, and how
    many more there are that build on some system with no mud.toml."""
    rows = json.loads((HERE / "projects.json").read_text(encoding="utf-8"))["projects"]
    plain = {}
    for row in rows:
        states = [row[system]["state"] for system in SYSTEMS]
        if "fails" in states:
            raise SystemExit(f"error: data/projects.json: {row['name']} builds with CMake and not with mud, and the pages say that no project does")
        if "builds" in states and not row["options"]:
            plain[row["name"]] = row, set(states) - {"untried", "unsupported"} == {"builds"}
    for name in NAMED:
        if name not in plain or not plain[name][1]:
            raise SystemExit(f"error: data/projects.json: {name} did not build everywhere it was tried, and the landing page names it")
    return {"named": [{"name": label, "url": plain[name][0]["url"]} for name, label in NAMED.items()], "more": len(plain) - len(NAMED), "all": len(rows)}


def recipe_sizes() -> dict[str, Any]:
    """The medians of data/recipe-sizes.json, which data/compare_recipes.py writes."""
    measured = json.loads((HERE / "recipe-sizes.json").read_text(encoding="utf-8"))
    rows = measured["libraries"]

    def medians(some: list[dict[str, Any]], which: int) -> dict[str, int]:
        return {key: round(median(row[key][which] for row in some)) for key in ("mud", "vcpkg", "conan", "conan_all")}

    kinds = [
        {"kind": kind, "count": len(some), **medians(some, 0)}
        for kind in ("cmake", "sources", "commands")
        for some in [[row for row in rows if row["kind"] == kind]]
    ]
    shorter = [r["name"] for r in rows if min(r["vcpkg"][0], r["conan"][0]) <= r["mud"][0]]
    return {
        "count": len(rows), "measured": measured["measured"], "lines": medians(rows, 0), "characters": medians(rows, 1),
        "kinds": kinds, "mudNotShortest": shorter,
        "shown": {"name": measured["shown"]["name"], **{k: len(measured["shown"][k]) for k in ("mud", "vcpkg", "conan")}},
    }


def sources() -> dict[str, Any]:
    """The commits the site is made from, and when: served as /build.json, which the workflow compares
    with what the three repositories have by then. SOURCE_DATE_EPOCH gives the time; without it,
    it is that of the newest commit, so that two builds of the same sources are the same."""
    def head(folder: Path) -> list[str]:
        return subprocess.run(["git", "log", "-1", "--format=%H %ct"], cwd=folder, check=True, capture_output=True, text=True).stdout.split()

    found = {name: (url, *head(folder)) for name, url, folder in (("site", SITE_URL, SITE), ("tool", TOOL_URL, TOOL), ("index", INDEX_URL, INDEX))}
    time = int(os.environ.get("SOURCE_DATE_EPOCH") or max(int(seconds) for _, _, seconds in found.values()))
    return {
        "built": datetime.fromtimestamp(time, UTC).strftime("%Y-%m-%dT%H:%M:%SZ"),
        **{name: {"repository": url, "commit": commit} for name, (url, commit, _) in found.items()},
    }


def landing(libraries: list[dict[str, Any]]) -> dict[str, Any]:
    """Every number of the landing page."""
    by_name = {data["name"]: data for data in libraries}
    sizes = recipe_sizes()
    kinds = {
        kind: {"count": len(lines), "median": round(median(lines))}
        for kind in ("cmake", "sources", "commands")
        for lines in [[d["recipe"]["lines"] for d in libraries if d["defaults"]["kind"] == kind]]
    }
    systems = []
    for i, system in enumerate(SYSTEMS):
        states = [d["platforms"][i]["state"] for d in libraries]
        systems.append(
            {
                "name": SYSTEM_NAMES[system], "machine": MACHINES[system], "entries": len(states) - states.count("na"),
                "pass": states.count("pass"), "fail": states.count("fail"), "unknown": states.count("unknown"),
            }
        )
    dates = sorted(p["date"] for d in libraries for p in d["platforms"] if p["state"] in ("pass", "fail"))
    # From the shortest build a reader knows to the longest.
    builds = {
        n: {"seconds": by_name[n]["platforms"][0]["seconds"], "with": by_name[n]["platforms"][0]["builtWith"]}
        for n in ("fmt", "protobuf", "qt")
    }
    licence = next((p.name for p in sorted(TOOL.glob("LICENSE*"))), None)
    return {
        "libraries": len(libraries),
        "sizes": sizes,
        "lines": round(median(d["recipe"]["lines"] for d in libraries)),
        # What each version takes besides what all versions share.
        "versionLines": round(median(recipe_lines(d["recipe"]["files"][1]["text"]) for d in libraries)),
        "kinds": kinds,
        "systems": systems,
        "everywhere": sum(all(p["state"] == "pass" for p in d["platforms"]) for d in libraries),
        "from": dates[0], "to": dates[-1],
        "builds": builds,
        "recipes": {name: data["recipe"] for name, data in by_name.items() if name == sizes["shown"]["name"]},
        "project": (TOOL / "examples" / "word-count" / "mud.toml").read_text(encoding="utf-8").strip(),
        # A letter for each library on each system, in the order of the names.
        "names": [d["name"] for d in libraries],
        "states": [
            "".join({"pass": "p", "fail": "f", "na": "n", "unknown": "u"}[d["platforms"][i]["state"]] for d in libraries)
            for i in range(len(SYSTEMS))
        ],
        "projects": built_projects(),
        "licence": licence,
    }


def llms_text(libraries: list[dict[str, Any]]) -> str:
    lines = [
        "# mudskipper (mud)", "",
        "> Build and package tool for C and C++ that drives CMake and Ninja underneath.", "",
        "## Documentation", "",
    ]
    lines += [f"- [{title}]({WHOLE}docs/{'' if slug == 'index' else slug + '/'}): {about}" for slug, title, about, _ in build.USER_PAGES]
    lines += [
        "", "## Libraries of the mud index", "",
        "Each file is JSON: the lines to type, the names the library answers to, what the default build has, "
        "what to add for more, the systems it was tested on, its versions and its recipe. "
        "The page for a person is at the same address with `/` in place of `.json`.", "",
    ]
    for data in libraries:
        works = [p["name"] for p in data["platforms"] if p["state"] == "pass"]
        said = f"{data['version']}; {data['description'].rstrip('.')}; " + (f"works on {', '.join(works)}" if works else "not known to work on any system")
        lines.append(f"- [{data['name']}]({WHOLE}lib/{data['name']}.json): {said}")
    return "\n".join(lines) + "\n"


def write_json(path: Path, value: Any, indent: int | None = 1) -> None:
    separators = None if indent else (",", ":")
    path.write_text(json.dumps(value, ensure_ascii=False, indent=indent, separators=separators) + "\n", encoding="utf-8")


def main() -> int:
    if (OUT / "libraries").exists():
        shutil.rmtree(OUT / "libraries")
    (OUT / "libraries").mkdir(parents=True)
    registry = Registry()
    libraries = [registry.library(name) for name in registry.libraries]
    for data in libraries:
        write_json(OUT / "libraries" / f"{data['name']}.json", data)
    write_json(OUT / "search.json", [registry.search_record(data) for data in libraries], indent=None)
    write_json(OUT / "docs.json", navigation())
    write_json(OUT / "build.json", sources())
    write_json(OUT / "landing.json", landing(libraries))
    (OUT / "llms.txt").write_text(llms_text(libraries), encoding="utf-8")
    print(f"{len(libraries)} libraries, {sum(len(data['versions']) for data in libraries)} versions")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
