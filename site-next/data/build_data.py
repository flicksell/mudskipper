#!/usr/bin/env python3
"""Writes what the pages are made from into .data/: one JSON file per library, and the lists.

  python3 data/build_data.py

  .data/libraries/<name>.json   everything the site says of a library; served beside its page
  .data/search.json             the library search's index
  .data/docs.json               the user documents, in the order of the navigation
  .data/llms.txt

Read from the repository: the recipe, what it installs, its example program and what the Library
Corpus measured (through site/libraries.py), the notes file (data/notes.py), the history of
registry/ in git, and the two files the fetch scripts beside this one write.
"""

from __future__ import annotations

from collections import defaultdict
import json
import os
from pathlib import Path
import posixpath
import re
import shutil
import subprocess
import sys
from typing import Any

HERE = Path(__file__).resolve().parent
SITE_NEXT = HERE.parent
sys.path[:0] = [str(HERE), str(SITE_NEXT.parent / "site")]
import build  # noqa: E402  (site/build.py: the list of user documents)
import libraries as lib_site  # noqa: E402
from libraries import GITHUB_REPO, SYSTEM_NAMES, TOOL_SOURCES  # noqa: E402
from notes import NotesError, read_notes  # noqa: E402
from status import REPO_ROOT, SYSTEMS, load_status  # noqa: E402

CONFIG = json.loads((SITE_NEXT / "site.json").read_text(encoding="utf-8"))
SITE = CONFIG["origin"] + os.environ.get("SITE_BASE", CONFIG["base"]).rstrip("/")
OUT = SITE_NEXT / ".data"
NOTES = SITE_NEXT / "notes"
BLOB = f"{GITHUB_REPO}/blob/main"
# The machines the corpus runs on and, from docs/compilers.md, their compilers: status.json has
# neither.
MACHINES = {"linux": "Ubuntu 24.04, x86-64", "macos": "macOS 15, arm64", "windows": "Windows Server 2025, x86-64"}
COMPILERS = {"linux": "GCC 13", "macos": "Apple Clang, Xcode 16.4", "windows": "MSVC 19.52"}
LONG_BUILD_SECONDS = 600
LARGE_BUILD_GIB = 5

# A category for a library whose notes give none: the first ones with a word among the topics of
# its repository.
TOPIC_CATEGORIES = {
    "Web": "http http-server https web webserver websocket websockets http2 http-client web-framework rest-api url",
    "Networking": "networking network mqtt udp tcp quic dns zeromq rpc sockets socket ssh io libuv messaging iot kafka",
    "Cryptography": "cryptography crypto encryption ssl tls hash hashing password-hash jwt security",
    "Databases": "database sql nosql postgresql sqlite sqlite3 mongodb redis key-value orm mysql",
    "Serialization": "serialization json cbor msgpack messagepack xml yaml toml csv protobuf marshalling binary-serialization flatbuffers json-parser xml-parser ini",
    "Compression": "compression zip zlib xz zstd lz4 brotli gzip decompression archive",
    "Text": "unicode utf8 utf-8 text formatting regular-expression regex markdown template-engine parser parsing parser-combinators",
    "Logging": "logging logger logging-library stacktrace",
    "Testing": "testing tdd bdd unit-testing test-framework benchmark mocking",
    "Command line": "cli terminal argument-parser command-line tui readline console",
    "GUI": "gui ui imgui widget qt user-interface",
    "Graphics": "graphics opengl vulkan directx rendering 3d gpu metal shader fonts font 2d svg egl",
    "Games": "game-development gamedev game-engine game game-dev games entity-component-system physics-engine",
    "Images": "png jpeg image-processing images webp image avif openexr computer-vision ocr",
    "Audio": "audio mp3 flac ogg synthesizer sound music opus midi",
    "Math": "math matrix linear-algebra geometry blas lapack simd simulation",
    "Concurrency": "concurrency multithreading async coroutines threadpool thread-pool parallel lock-free taskparallelism",
    "Scripting": "lua scripting-language javascript-engine interpreter lua-bindings",
}
COPYLEFT = re.compile(r"\b(A?GPL|LGPL)-")


def rewrite_links(text: str, folder: str) -> str:
    """Links by their whole address, for whoever reads the JSON; the build shortens the pages'. A file of `folder` links to
    `<name>.toml` or `<name>.md` for a library and to anything else of the repository by path."""

    def rewrite(match: re.Match[str]) -> str:
        target, hash_, anchor = match.group(1).partition("#")
        if re.match(r"[a-z]+:", target) or not target:
            return match.group(0)
        path = posixpath.normpath(posixpath.join(folder, target))
        library = re.fullmatch(r"(?:registry|docs/libraries)/([^/]+)\.(?:toml|md)", path)
        document = re.fullmatch(r"docs/([^/]+)\.md", path)
        if library and (REPO_ROOT / "registry" / f"{library.group(1)}.toml").is_file():
            return f"]({SITE}/lib/{library.group(1)}/)"
        if document and any(document.group(1) == page[0] for page in build.USER_PAGES):
            return f"]({SITE}/docs/{document.group(1)}/{hash_}{anchor})"
        if not (REPO_ROOT / path).exists():
            raise SystemExit(f"error: {folder}: broken link `{match.group(1)}`")
        kind = "tree" if (REPO_ROOT / path).is_dir() else "blob"
        return f"]({GITHUB_REPO}/{kind}/main/{path}{hash_}{anchor})"

    return re.sub(r"\]\(([^)\s]+)\)", rewrite, text)


def version_history() -> dict[str, list[dict[str, str]]]:
    """Each version an entry has had and the day it came, oldest first, from the history of
    registry/. Empty in a checkout without its history, where the pages leave the days out."""
    def git(*args: str) -> str:
        return subprocess.run(["git", *args], cwd=REPO_ROOT, check=True, capture_output=True, text=True).stdout

    if git("rev-parse", "--is-shallow-repository").strip() == "true":
        return {}
    versions: dict[str, list[dict[str, str]]] = defaultdict(list)
    day = name = ""
    for line in git("log", "-p", "--reverse", "--format=@@@ %cs", "--", "registry/*.toml").splitlines():
        if line.startswith("@@@ "):
            day = line[4:]
        elif line.startswith("+++ b/registry/"):
            name = Path(line[6:]).stem
        elif (found := re.fullmatch(r'\+version = "([^"]+)".*', line)) and name:
            if found.group(1) not in [v["version"] for v in versions[name]]:
                versions[name].append({"version": found.group(1), "added": day})
    return versions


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


class Registry:
    def __init__(self) -> None:
        self.libraries = {lib["name"]: lib for lib in lib_site.load_libraries()}
        self.upstream = json.loads((HERE / "upstream.json").read_text(encoding="utf-8"))
        self.runs = load_status()["libraries"]
        self.measured: dict[tuple[str, str], dict[str, Any]] = {}
        for row in json.loads((HERE / "measured.json").read_text(encoding="utf-8")):
            lib = self.libraries.get(row["library"])
            # Only of the measurement the page shows: another run or an entry changed since is not it.
            if lib and lib["systems"][row["system"]]["state"] == "pass" and lib["systems"][row["system"]]["run"] == row["run"]:
                self.measured[row["library"], row["system"]] = row
        self.history = version_history()
        self.notes: dict[str, dict[str, Any]] = {}
        for path in sorted(NOTES.glob("*.md")):
            if path.stem not in self.libraries:
                raise SystemExit(f"error: notes/{path.name}: the mud index has no library of that name")
            try:
                self.notes[path.stem] = read_notes(path)
            except NotesError as exc:
                raise SystemExit(f"error: notes/{exc}") from exc
        # The names a lookup can use, for what a library asked for and did not get.
        self.by_name = {}
        for name, lib in self.libraries.items():
            for known in [name, *lib["entry"].get("find", [])]:
                self.by_name[known.lower()] = name
        self.used_by: dict[str, set[str]] = defaultdict(set)
        for name in self.libraries:
            for used in self.direct(name):
                self.used_by[used].add(name)

    def direct(self, name: str, system: str | None = None) -> set[str]:
        """The libraries it was built with, or that its recipe names."""
        lib = self.libraries[name]
        found: set[str] = set()
        for each in [system] if system else SYSTEMS:
            settings = lib_site.on_system(lib["entry"], each)
            # A build that failed also says what it was made with; one of an older recipe does not.
            if lib["systems"][each]["state"] in ("pass", "fail"):
                found |= set(self.runs[name][lib["version"]][each].get("deps", []))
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
            return {"state": "example", "label": label, "url": rewrite_links(f"]({url})", "registry")[2:-1]}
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
                    raise SystemExit(f"error: notes/{name}.md: the mud index has no `{added}`")
            rows.append(
                {
                    "for": need["for"],
                    "add": need["add"],
                    "set": [{k: v for k, v in s.items() if v is not None} for s in need["set"]],
                    "setText": rewrite_links(need["setText"], "registry"),
                    "manifest": dependency_line(self.libraries[name], need["set"]) if need["set"] else "",
                    "note": rewrite_links(need["note"], "registry"),
                    "built": self.built(name, need),
                }
            )
        return rows

    def optional(self, name: str) -> list[dict[str, Any]]:
        """What its build asked for, did without, and would use: by the mud index's name where
        there is one."""
        asked: dict[str, list[str]] = defaultdict(list)
        for system in SYSTEMS:
            for wanted in self.measured.get((name, system), {}).get("optional_not_found", []):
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

    def programs(self, lib: dict[str, Any]) -> list[dict[str, Any]]:
        """The programs a `commands` recipe runs, which mud does not install."""
        rows = []
        for system in lib["entry"].get("systems", SYSTEMS):
            settings = lib_site.on_system(lib["entry"], system)
            if settings.get("build") == "commands":
                tools = settings["commands"].get("tools", [])
                rows.append({"system": system, "programs": [{"name": t, "from": TOOL_SOURCES.get((system, t), "")} for t in tools]})
        return rows

    def platforms(self, lib: dict[str, Any]) -> list[dict[str, Any]]:
        rows = []
        for system in SYSTEMS:
            said = lib["systems"][system]
            row = {
                "system": system, "name": SYSTEM_NAMES[system], "machine": MACHINES[system],
                "compiler": COMPILERS[system], "state": said["state"], "detail": said["detail"],
            }
            if "run" in said:
                row |= {"date": said["date"], "run": f"{GITHUB_REPO}/actions/runs/{said['run']}"}
            found = self.measured.get((lib["name"], system), {})
            also = [b for b in found.get("built", []) if b != lib["name"]]
            if lib["name"] in found.get("built", []):
                row |= {"seconds": found["seconds"], "builtWith": also}
                row |= {k: found[v] for k, v in (("diskGib", "disk_gib"), ("storeGib", "store_gib")) if v in found}
            rows.append(row)
        return rows

    def versions(self, lib: dict[str, Any], notes: dict[str, Any]) -> list[dict[str, Any]]:
        withdrawn = {}
        if "withdrawn" in notes:
            version, _, reason = notes["withdrawn"].partition(" ")
            withdrawn[version] = reason
        known = self.history.get(lib["name"], [])
        if lib["version"] not in [v["version"] for v in known]:
            known = [*known, {"version": lib["version"]}]
        rows = []
        for entry in known:
            current = entry["version"] == lib["version"]
            systems = {s: lib["systems"][s]["state"] for s in SYSTEMS} if current else {}
            rows.append({**entry, "current": current, "systems": systems, "withdrawn": withdrawn.pop(entry["version"], "")})
        if withdrawn:
            raise SystemExit(f"error: notes/{lib['name']}.md: the mud index never had version {', '.join(withdrawn)}")
        rows.sort(key=lambda r: not r["current"])
        return rows

    def warnings(self, lib: dict[str, Any], licence: str, archived: bool, platforms: list[dict[str, Any]]) -> list[str]:
        """What the data itself says to warn of."""
        said = []
        fails = [row["name"] for row in platforms if row["state"] == "fail"]
        if fails:
            said.append(f"**Fails on {lib_site.joined(fails)}.** The reason is under Platforms.")
        if archived:
            said.append("**No longer maintained.** Its repository is archived: it gets no fixes.")
        if COPYLEFT.search(licence) and "warnings" not in self.notes.get(lib["name"], {}):
            said.append(f"**{licence} and static linking.** `mud` links every library into your program. Read what this licence asks of a program that contains the library before you distribute one.")
        slow = [r for r in platforms if r.get("seconds", 0) >= LONG_BUILD_SECONDS or r.get("diskGib", 0) >= LARGE_BUILD_GIB]
        if slow:
            each = "; ".join(
                f"{r['name']} {round(r['seconds'] / 60)} minutes" + (f" and {r['diskGib']:.0f} GiB of disk" if r.get("diskGib", 0) >= 1 else "")
                for r in slow
            )
            said.append(f"**The first build is large.** Measured: {each}. After that it is in the store.")
        return said

    def example(self, lib: dict[str, Any]) -> dict[str, Any] | None:
        if lib["program"] is None:
            return None
        path, text = lib["program"]
        dependencies = "\n".join(f'{lib_site.toml_key(n)} = "{v}"' for n, v in lib["program_deps"].items())
        folder = REPO_ROOT / "tests" / "corpus" / "consumers" / lib["name"]
        if folder.is_dir():
            manifest = (folder / "mud.toml").read_text(encoding="utf-8").strip()
            sources = sorted(folder.glob("*.cpp"))
            files = [{"name": "CMakeLists.txt", "lang": "cmake", "text": text.rstrip()}]
            files += [{"name": s.name, "lang": "cpp", "text": s.read_text(encoding="utf-8").rstrip()} for s in sources]
        else:
            manifest = '[package]\nname = "example"\nversion = "0.1.0"'
            files = [{"name": path, "lang": "c" if path.endswith(".c") else "cpp", "text": text.rstrip()}]
        manifest = {"name": "mud.toml", "lang": "toml", "text": f"{manifest}\n\n[dependencies]\n{dependencies}"}
        return {"files": [manifest, *files], "dependencies": list(lib["program_deps"]), "systems": [s for s in SYSTEMS if lib["systems"][s]["state"] == "pass"]}

    def categories(self, notes: dict[str, Any], topics: list[str]) -> list[str]:
        if "categories" in notes:
            return notes["categories"]
        return [c for c, words in TOPIC_CATEGORIES.items() if set(words.split()) & set(topics)][:3]

    def library(self, name: str) -> dict[str, Any]:
        lib = self.libraries[name]
        entry, notes = lib["entry"], self.notes.get(name, {})
        upstream = self.upstream["libraries"].get(name, {})
        links = [{"name": "Source", "url": re.sub(r"\.git$", "", lib["source_url"])}]
        if upstream.get("repository") and upstream["repository"].lower() not in lib["source_url"].lower():
            links.append({"name": "Repository", "url": f"https://github.com/{upstream['repository']}"})
        homepage = notes.get("homepage") or upstream.get("homepage", "")
        if homepage and re.match(r"https?://", homepage):
            links.append({"name": "Website", "url": homepage})
        if notes.get("documentation"):
            links.append({"name": "Documentation", "url": notes["documentation"]})
        description, said_by = next(
            (text, by)
            for text, by in (
                (notes.get("description", ""), "notes"),
                (upstream.get("description", ""), "GitHub"),
                (f"C and C++ library from {re.sub(r'^https?://', '', links[0]['url'])}", "recipe"),
            )
            if text
        )
        licence = notes.get("licence") or upstream.get("licence", "")
        platforms = self.platforms(lib)
        settings_target = lib["target"]
        cmake = [f"find_package({lib['find_name']} REQUIRED)"]
        if settings_target:
            cmake.append(f"target_link_libraries(your_target PRIVATE {settings_target})")
        old_note = rewrite_links(lib["note"], "docs/libraries") if lib["note"] and not notes else ""
        git = "git" in entry
        return {
            "name": name,
            "version": lib["version"],
            "description": description,
            "descriptionFrom": said_by,
            "licence": licence,
            "licenceFrom": "notes" if notes.get("licence") else "GitHub" if licence else "",
            "categories": self.categories(notes, upstream.get("topics", [])),
            "links": links,
            "source": {
                "url": lib["source_url"], "tag": entry.get("tag", ""), "commit": entry.get("rev", ""), "sha256": entry.get("sha256", ""),
            },
            "use": {
                "manifest": f'[dependencies]\n{lib_site.toml_key(name)} = "{lib["version"]}"',
                "cmake": "\n".join(cmake),
                "example": self.example(lib),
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
                "build": lib_site.build_sentence(entry),
                "kind": lib["build"],
                "headerOnly": lib["build"] == "sources" and not entry["sources"].get("files"),
                "trimmed": lib["build"] == "cmake" and entry.get("trim") is not False,
                "options": self.options(lib),
                "optional": self.optional(name),
                "notes": rewrite_links(notes.get("defaults", ""), "registry"),
            },
            "needs": self.needs(name),
            "needsText": rewrite_links(notes.get("needsText", ""), "registry"),
            "platforms": platforms,
            "platformsText": rewrite_links(notes.get("platforms", ""), "registry"),
            "systems": entry.get("systems", list(SYSTEMS)),
            "systemsWhy": lib["comments"].get("systems", ""),
            "machine": {
                "install": notes.get("install", {}),
                "programs": self.programs(lib),
                # What the corpus saw it use, which includes what it could have done without.
                "ran": {s: self.measured[name, s]["programs"] for s in SYSTEMS if self.measured.get((name, s), {}).get("programs")},
                "libraries": self.measured.get((name, "linux"), {}).get("machine_libraries", []),
            },
            "versions": self.versions(lib, notes),
            "otherVersion": f'[dependencies]\n{lib_site.toml_key(name)} = {{ git = "{entry["git"]}", tag = "{entry.get("tag") or "v1.2.3"}" }}' if git else "",
            "dependsOn": {s: sorted(self.direct(name, s)) for s in SYSTEMS if s in entry.get("systems", SYSTEMS)},
            "usedBy": sorted(self.used_by[name]),
            "warnings": self.warnings(lib, licence, upstream.get("archived", False), platforms),
            "warningsText": rewrite_links(notes.get("warnings", ""), "registry"),
            "notesText": old_note,
            "recipe": {
                "text": lib["raw"],
                "lines": sum(1 for line in lib["raw"].splitlines() if line.strip() and not line.startswith("#")),
                "url": f"{BLOB}/registry/{name}.toml",
            },
            "improve": improve_url(name, bool(notes), bool(lib["note"])),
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
            "n": data["name"], "v": data["version"], "d": data["description"], "c": data["categories"],
            "f": [f for f in record["find"] if f.lower() != data["name"]], "t": record["targets"], "p": record["pkgconfig"],
            "h": list(dict.fromkeys([*headers, *lib["headers"]])), "l": record["libraries"],
            "k": [*topics, *(need["for"] for need in data["needs"])],
            "u": len(data["usedBy"]),
            "s": "".join({"pass": "p", "fail": "f", "na": "n", "unknown": "u"}[record["systems"][s]] for s in SYSTEMS),
        }
        return {k: v for k, v in short.items() if v}


def improve_url(name: str, notes: bool, old_note: bool) -> str:
    """Where a reader adds what the page lacks: the notes file, or a new one with its first lines."""
    if notes:
        return f"{GITHUB_REPO}/edit/site-next/site-next/notes/{name}.md"
    if old_note:
        return f"{GITHUB_REPO}/edit/main/docs/libraries/{name}.md"
    return f"{GITHUB_REPO}/new/site-next/site-next/notes?filename={name}.md"


def llms_text(libraries: list[dict[str, Any]]) -> str:
    lines = [
        "# mudskipper (mud)", "",
        "> Build and package tool for C and C++ that drives CMake and Ninja underneath.", "",
        "## Documentation", "",
    ]
    lines += [f"- [{title}]({SITE}/docs/{'' if slug == 'index' else slug + '/'}): {about}" for slug, title, about, _ in build.USER_PAGES]
    lines += [
        "", "## Libraries of the mud index", "",
        "Each file is JSON: the lines to type, the names the library answers to, what the default build has, "
        "what to add for more, the systems it was measured on, its versions and its recipe. "
        "The page for a person is at the same address with `/` in place of `.json`.", "",
    ]
    for data in libraries:
        works = [p["name"] for p in data["platforms"] if p["state"] == "pass"]
        said = f"{data['version']}; {data['description'].rstrip('.')}; " + (f"works on {', '.join(works)}" if works else "not measured to work on any system")
        lines.append(f"- [{data['name']}]({SITE}/lib/{data['name']}.json): {said}")
    return "\n".join(lines) + "\n"


def write_json(path: Path, value: Any, indent: int | None = 1) -> None:
    separators = None if indent else (",", ":")
    path.write_text(json.dumps(value, ensure_ascii=False, indent=indent, separators=separators) + "\n", encoding="utf-8")


def main() -> int:
    if OUT.exists():
        shutil.rmtree(OUT)
    (OUT / "libraries").mkdir(parents=True)
    registry = Registry()
    libraries = [registry.library(name) for name in registry.libraries]
    for data in libraries:
        write_json(OUT / "libraries" / f"{data['name']}.json", data)
    write_json(OUT / "search.json", [registry.search_record(data) for data in libraries], indent=None)
    write_json(OUT / "docs.json", [{"slug": s, "title": t, "description": d, "group": g} for s, t, d, g in build.USER_PAGES])
    (OUT / "llms.txt").write_text(llms_text(libraries), encoding="utf-8")
    categorised = sum(bool(data["categories"]) for data in libraries)
    print(f"{len(libraries)} libraries, {len(registry.notes)} with notes, {categorised} with a category")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
