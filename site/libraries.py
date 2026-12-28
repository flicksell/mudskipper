"""What the site says about each library of the index: a page, a row of the index, a search record.

Everything here is read from the repository: the library at its newest version, with its example and
what the index's builds measured of it (index/, a copy of the index), the upstream spelling of its
CMake names (corpus/libraries.toml), and an optional hand-written note (docs/libraries/<name>.md). A page is Markdown,
written as if it were docs/libraries/<name>.md, so that links in a note and in the generated text
are relative to one place; site/build.py renders it.
"""

from __future__ import annotations

from pathlib import Path
import re
import tomllib
from typing import Any

from status import INDEX, REPO_ROOT, SYSTEMS, digest, load_status, load_tree

import library  # noqa: E402  (the index's own reader, which status.py finds)

NOTES_DIR = REPO_ROOT / "docs" / "libraries"
GITHUB_REPO = "https://github.com/flicksell/mudskipper"

SYSTEM_NAMES = {"linux": "Linux", "macos": "macOS", "windows": "Windows"}
MACHINE_NAMES = {
    "linux": "Linux (Ubuntu 24.04, x86-64)",
    "macos": "macOS (macOS 15, arm64)",
    "windows": "Windows (MSVC, x86-64)",
}
STATE_LABELS = {"pass": "Works", "fail": "Fails", "na": "Not built there", "unknown": "Not measured"}
# Where a program a recipe names comes from (docs/platforms.md), when the system has no such thing.
TOOL_SOURCES = {
    ("windows", "perl"): "Strawberry Perl, `winget install StrawberryPerl.StrawberryPerl`",
    ("windows", "nmake"): "comes with Visual Studio",
    ("windows", "ninja"): "comes with Visual Studio",
    ("windows", "nasm"): "`winget install NASM.NASM`",
    ("windows", "cmd"): "part of Windows",
    ("windows", "meson"): "`pip install meson`",
    ("linux", "meson"): "`pip install meson`",
    ("macos", "meson"): "`pip install meson`",
}
LONG_LIST = 12


# ---------------------------------------------------------------------------
# Reading
# ---------------------------------------------------------------------------

def read_installs() -> dict[tuple[str, str], dict[str, list[str]]]:
    """(library, version) -> its pkg-config modules (`pc`) and headers (`include`)."""
    rows = {}
    for line in (INDEX / "measured" / "installs.txt").read_text(encoding="utf-8").splitlines():
        words = line.split()
        if words and not line.startswith("#"):
            parts = dict(word.split("=", 1) for word in words[2:])
            rows[words[0], words[1]] = {k: v.split(",") for k, v in parts.items()}
    return rows


def read_comments(raw: str) -> dict[str, str]:
    """An entry's comments by the key or table each stands above ("options.SDL_SHARED",
    "windows"); the one at the top of the file is under "name"."""
    comments: dict[str, str] = {}
    pending: list[str] = []
    table = key = ""
    for line in raw.splitlines():
        if line.startswith("#"):
            pending.append(line.lstrip("# ").rstrip())
            continue
        header = re.match(r"\[+([^\]\[]+)\]+\s*$", line)
        assignment = re.match(r"([A-Za-z0-9_\-\"'.]+)\s*=", line)
        if header:
            table = key = header.group(1)
        elif assignment:
            key = f"{table}.{assignment.group(1)}" if table else assignment.group(1)
        elif line.lstrip().startswith("#"):  # inside an array: about the key that holds it
            comments[key] = f"{comments.get(key, '')} {line.lstrip('# ').rstrip()}".strip()
            continue
        else:
            continue
        if pending:
            comments[key] = f"{comments.get(key, '')} {' '.join(pending)}".strip()
            pending = []
    if pending:
        comments["name"] = f"{comments.get('name', '')} {' '.join(pending)}".strip()
    return comments


# The builds whose usual commands mud knows, with the programs these run (docs/contracts/backends.md).
BUILD_SYSTEMS = {"autotools": ["sh", "make"], "meson": ["meson", "ninja"]}


def on_system(entry: dict[str, Any], system: str) -> dict[str, Any]:
    """The entry's settings on one system (docs/contracts/index.md, "Settings by system")."""
    settings = {k: v for k, v in entry.items() if k not in SYSTEMS}
    table = entry.get(system, {})
    if table.get("build", settings.get("build")) != settings.get("build"):
        settings.pop("sources", None)
        settings.pop("commands", None)
    elif "commands" in table and settings.get("build") in BUILD_SYSTEMS:
        settings["build"] = "commands"  # a recipe of its own in place of the build system's
    for key, value in table.items():
        if key in ("options", "aliases", "find-variables", "vendor"):
            merged = {**settings.get(key, {}), **value}
            settings[key] = {k: v for k, v in merged.items() if v != {"unset": True}}
        else:
            settings[key] = value
    return settings


def support(entry: dict[str, Any], program: Any, status: dict[str, Any], system: str) -> dict[str, Any]:
    """What may be said of a library on one system: a state of STATE_LABELS, the run it is from
    and a detail. A measurement of an entry or example program that changed since is not one of
    what the page shows, so the page says when it was and what it found, and "not measured"."""
    if system not in entry.get("systems", SYSTEMS):
        only = " and ".join(SYSTEM_NAMES[s] for s in entry["systems"])
        return {"state": "na", "detail": f"The index builds it on {only} only."}
    measured = status["libraries"].get(entry["name"], {}).get(str(entry["version"]), {}).get(system)
    if measured is None:
        return {"state": "unknown", "detail": ""}
    run = {"run": measured["run"], "date": status["runs"][measured["run"]]["date"][:10]}
    reason = measured.get("reason", "")
    if measured["of"] != digest(entry, program, system):
        found = "it worked" if measured["result"] == "pass" else f"it failed ({reason})"
        return {"state": "unknown", "detail": f"Changed since the last run, in which {found}", **run}
    return {"state": measured["result"], "detail": reason, **run}


def load_libraries() -> list[dict[str, Any]]:
    status = load_status()
    installs = read_installs()
    ranked = tomllib.loads((REPO_ROOT / "corpus" / "libraries.toml").read_text(encoding="utf-8"))
    corpus = {lib["name"]: lib for lib in ranked["library"]}

    libraries = []
    tree = load_tree(REPO_ROOT)
    index = library.load_index(INDEX)
    for name, (entry, program) in tree.items():
        newest = index[name].newest
        files = [index[name].folder / "library.toml", newest.folder / "source.toml"]
        recipe = [(path.relative_to(INDEX).as_posix(), path.read_text(encoding="utf-8").rstrip("\n")) for path in files]
        installed = installs.get((name, newest.version), {})
        note = NOTES_DIR / f"{name}.md"
        measured = status["libraries"].get(name, {}).get(str(entry["version"]), {})
        systems = {s: support(entry, program, status, s) for s in SYSTEMS}
        settings = library.example_settings(newest.example)
        # mud builds everything static unless asked otherwise, so an upstream's shared targets are not there.
        upstream = [t for t in corpus.get(name, {}).get("main_targets", []) if "shared" not in t.lower()]
        own = f"{name}::{name}" if entry.get("build") == "sources" else ""
        named = [t for t in entry.get("aliases", {}) if "::" in t]
        found = [t for s in SYSTEMS for t in measured.get(s, {}).get("targets", [])]
        candidates = [settings.get("target"), *entry.get("targets", []), *named, *found, own, *upstream]
        target = next((t for t in candidates if t), "")
        libraries.append(
            {
                "name": name,
                "title": index[name].title,
                "about": newest.about,
                "version": newest.version,
                "versions": index[name].versions,  # oldest first, each with why it is withdrawn, if it is
                "entry": entry,
                "recipe": recipe,  # (path in the index, text) of library.toml and source.toml
                "example": newest.example,
                "comments": {k: v for _, text in recipe for k, v in read_comments(text).items()},
                "build": entry.get("build", "cmake"),
                "source_url": entry.get("git") or entry["url"],
                "pkgconfig": installed.get("pc", []),
                "headers": installed.get("include", []),
                "target": target,
                "upstream_targets": upstream,
                "find_name": find_name(entry, target, corpus.get(name, {}).get("find_package_names", [])),
                "program": program,
                "program_deps": {n: str(tree[n][0]["version"]) for n in [name, *settings.get("deps", [])]},
                "systems": systems,
                # A build can also use a library its own project fetches, which has no page here.
                "deps": {
                    s: [d for d in measured[s].get("deps", []) if d in tree]
                    for s in SYSTEMS
                    if systems[s]["state"] == "pass"
                },
                "note": note.read_text(encoding="utf-8").strip() if note.is_file() else "",
            }
        )
    return libraries


def find_name(entry: dict[str, Any], target: str, upstream: list[str]) -> str:
    """The name to write in `find_package` to get `target`, in the spelling the library's package
    has: file names differ by case on Linux, and an entry need not say its own name again."""
    names = entry.get("find", [])
    known = {n.lower() for n in [*names, entry["name"]]}
    space, _, component = target.partition("::")
    if space + component in names:  # Qt6::Core comes with Qt6Core
        return space + component
    spelled = [*names, *(n for n in [*upstream, space] if n.lower() in known), entry["name"]]
    return next((n for n in spelled if n.lower() == space.lower()), spelled[0])


# ---------------------------------------------------------------------------
# Writing: small pieces
# ---------------------------------------------------------------------------

def code(text: str) -> str:
    return f"`{text}`"


def codes(items: list[str]) -> str:
    return ", ".join(code(i) for i in items)


def joined(items: list[str]) -> str:
    return items[0] if len(items) == 1 else f"{', '.join(items[:-1])} and {items[-1]}"


def sentence(text: str) -> str:
    text = text.strip()
    return text if not text or text.endswith((".", ":")) else text + "."


def cell(text: str) -> str:
    return text.replace("|", "\\|")


def option_value(value: Any) -> str:
    if value == {"unset": True}:
        return "not set"
    if value == "":
        return "empty"
    return code({True: "ON", False: "OFF"}[value] if isinstance(value, bool) else str(value))


def toml_key(name: str) -> str:
    return name if re.fullmatch(r"[A-Za-z0-9_-]+", name) else f'"{name}"'


def shorten_url(url: str) -> str:
    s = re.sub(r"^https?://", "", url).removesuffix(".git")
    return s[:45] + "..." if len(s) > 48 else s


def fenced(lang: str, text: str) -> str:
    return f"```{lang}\n{text.rstrip()}\n```"


def library_link(name: str) -> str:
    return f"[{name}]({name}.md)"


# ---------------------------------------------------------------------------
# Writing: the sections of a page
# ---------------------------------------------------------------------------

def facts(lib: dict[str, Any]) -> str:
    entry = lib["entry"]
    url = lib["source_url"]
    if "git" in entry:
        pin = f"commit {code(entry['rev'])}"
        source = f"git repository [{shorten_url(url)}]({url}), " + (
            f"tag {code(entry['tag'])}, {pin}" if "tag" in entry else pin
        )
    else:
        source = f"archive [{url.rsplit('/', 1)[-1]}]({url}), SHA-256 {code(entry['sha256'])}"
    lines = [f"- **Version:** {lib['version']}", f"- **Source:** {source}"]
    if entry.get("repositories"):
        lines.append("- **Other addresses of it:** " + ", ".join(f"[{shorten_url(u)}]({u})" for u in entry["repositories"]))
    works = [SYSTEM_NAMES[s] for s in SYSTEMS if lib["systems"][s]["state"] == "pass"]
    lines.append(f"- **Measured to work on:** {joined(works) if works else 'no system yet'}")
    return "\n".join(lines)


def what_to_type(lib: dict[str, Any]) -> str:
    entry, comments = lib["entry"], lib["comments"]
    parts = [
        "## What to type",
        fenced("mud", f"$ mud add {lib['name']}"),
        "This works in a `mud` project and in an existing CMake project. `mud.toml` then has:",
        fenced("toml", f"[dependencies]\n{toml_key(lib['name'])} = \"{lib['version']}\""),
    ]
    lines = [f"find_package({lib['find_name']} REQUIRED)"]
    if lib["target"]:
        lines.append(f"target_link_libraries(your_target PRIVATE {lib['target']})")
    parts += [
        ("A `mud` project needs nothing more: `mud` links the library to it. " if lib["target"] else "")
        + "In a project with its own `CMakeLists.txt`, the usual lines get the copy `mud` built:",
        fenced("cmake", "\n".join(lines)),
    ]
    rows = [("`find_package` names", codes(list(dict.fromkeys([*entry.get("find", []), lib["find_name"], lib["name"]]))))]
    if entry.get("targets"):
        rows.append(("Targets `mud` links", codes(entry["targets"])))
    if entry.get("aliases"):
        rows.append(("Other target names", ", ".join(f"{code(a)} for {code(t)}" for a, t in entry["aliases"].items())))
    if entry.get("components"):
        rows.append(("Components", codes(entry["components"])))
    for label, key in (("`pkg-config` modules", "pkgconfig"), ("Headers and header folders", "headers")):
        names = lib[key]
        if names:
            more = f" and {len(names) - LONG_LIST} more, listed at the end of this page" if len(names) > LONG_LIST else ""
            rows.append((label, codes(names[:LONG_LIST]) + more))
    parts.append("What it answers to, in a project that looks it up:")
    parts.append("\n".join(["| Asked for as | Names |", "|---|---|", *(f"| {a} | {cell(b)} |" for a, b in rows)]))
    said = [sentence(comments[k]) for k in ("find", "targets", "aliases") if k in comments]
    if said:
        parts.append(" ".join(said))
    return "\n\n".join(parts)


def where_it_works(lib: dict[str, Any]) -> str:
    details = any(lib["systems"][s]["detail"] for s in SYSTEMS)
    rows = ["| System | Result | Measured |" + (" Details |" if details else ""), "|---|---|---|" + ("---|" if details else "")]
    for system in SYSTEMS:
        s = lib["systems"][system]
        run = f"[{s['date']}, run {s['run']}]({GITHUB_REPO}/actions/runs/{s['run']})" if "run" in s else ""
        row = f"| {MACHINE_NAMES[system]} | {STATE_LABELS[s['state']]} | {run} |"
        rows.append(row + (f" {cell(sentence(s['detail']))} |" if details else ""))
    parts = [
        "## Where it works",
        "\"Works\" means that the library was built and the example program below was built with it and ran, "
        "in a run of the Library Corpus.",
        "\n".join(rows),
    ]
    if "systems" in lib["comments"]:
        parts.append(sentence(lib["comments"]["systems"]))
    if "systems" in lib["entry"]:
        left_out = joined([SYSTEM_NAMES[s] for s in SYSTEMS if s not in lib["entry"]["systems"]])
        parts.append(f"On {left_out}, `mud` skips it when `mud.toml` names it, so one `mud.toml` serves every system.")
    return "\n\n".join(parts)


def example(lib: dict[str, Any]) -> str:
    if lib["program"] is None:
        return ""
    path, text = lib["program"]
    dependencies = "\n".join(f'{toml_key(n)} = "{v}"' for n, v in lib["program_deps"].items())
    parts = ["## A minimal program that uses it"]
    folder = lib["example"]
    if path == "CMakeLists.txt":
        manifest = (folder / "mud.toml").read_text(encoding="utf-8").strip()
        rel = folder.relative_to(REPO_ROOT).as_posix()
        parts += [
            f"A CMake project ([all its files]({GITHUB_REPO}/tree/main/{rel})), which exits with 0 when the library works. `mud.toml`:",
            fenced("toml", f"{manifest}\n\n[dependencies]\n{dependencies}"),
            "`CMakeLists.txt`:",
            fenced("cmake", text),
        ]
        for source in sorted(folder.glob("*.cpp")):
            parts += [f"{code(source.name)}:", fenced("cpp", source.read_text(encoding="utf-8"))]
    else:
        parts += [
            "It exits with 0 when the library works. `mud.toml`:",
            fenced("toml", f'[package]\nname = "example"\nversion = "0.1.0"\n\n[dependencies]\n{dependencies}'),
            f"{code(path)}:",
            fenced("c" if path.endswith(".c") else "cpp", text),
            "Then `mud run`.",
        ]
    return "\n\n".join(parts)


def build_sentence(settings: dict[str, Any]) -> str:
    kind = settings.get("build", "cmake")
    where = f" in the folder {code(settings['subdir'])}" if settings.get("subdir") else ""
    if kind == "cmake":
        return f"`mud` runs the library's own CMake build{where}."
    if kind == "sources":
        files = settings["sources"].get("files", [])
        if not files:
            return "Header-only: there is nothing to compile, and `mud` installs the headers."
        which = codes(files) if len(files) <= 4 else f"{len(files)} files or patterns the entry lists"
        text = f"`mud` compiles the library itself{where}, from {which}."
        extra = list(settings["sources"].get("libraries", {}))
        return text + (f" The same source also gives {codes(extra)}." if extra else "")
    if kind == "autotools":
        return f"`mud` runs the library's own configure script{where} and `make`."
    if kind == "meson":
        return f"`mud` runs the library's own Meson build{where}."
    return f"`mud` runs the library's own build{where}, which is not CMake, with the commands in the entry."


def setting_lines(settings: dict[str, Any], comments: dict[str, str], prefix: str) -> list[str]:
    """What the less common settings do, each with its comment."""
    said: list[tuple[str, str]] = []
    sources, commands = settings.get("sources", {}), settings.get("commands", {})
    if settings.get("submodules"):
        which = "all git submodules" if settings["submodules"] is True else f"the git submodules {codes(settings['submodules'])}"
        said.append(("submodules", f"Fetches {which} with the source."))
    for name, pin in settings.get("vendor", {}).items():
        at = pin.get("rev") or pin.get("sha256")
        url = pin.get("git") or pin["url"]
        said.append((f"vendor.{name}", f"Its build fetches {code(name)}, pinned to [{shorten_url(url)}]({url}) at {code(at)}."))
    if settings.get("find-variables"):
        pairs = joined([f"{code(name)} to {option_value(value)}" for name, value in settings["find-variables"].items()])
        said.append(("find-variables", f"Sets {pairs} before a project looks it up."))
    if settings.get("module-only"):
        said.append(("module-only", f"CMake's own Find module answers for {codes(settings['module-only'])}, not a file the library installs."))
    if settings.get("trim") is False:
        said.append(("trim", "Its tests, examples and tools are left on."))
    if sources.get("defines"):
        said.append(("sources.defines", f"Defines {codes(sources['defines'])}."))
    if sources.get("links"):
        said.append(("sources.links", f"Links the system's {codes(sources['links'])}."))
    needs = settings.get("deps", []) + sources.get("deps", []) + commands.get("deps", [])
    if needs:
        said.append(("deps", f"Needs {joined([library_link(d) for d in needs])}."))
    return [f"- {text} {sentence(comments.get(prefix + key, ''))}".rstrip() for key, text in said]


def options_text(options: dict[str, Any], comments: dict[str, str], prefix: str) -> list[str]:
    whys = {k: comments.get(f"{prefix}options.{k}", "") for k in options}
    parts = []
    if any(whys.values()):
        rows = ["| Option | Value | Why |", "|---|---|---|"]
        rows += [f"| {code(k)} | {cell(option_value(v))} | {cell(sentence(whys[k]))} |" for k, v in options.items()]
    else:
        rows = ["| Option | Value |", "|---|---|"]
        rows += [f"| {code(k)} | {cell(option_value(v))} |" for k, v in options.items()]
    parts.append("\n".join(rows))
    return parts


def programs_needed(entry: dict[str, Any]) -> str:
    """The programs a `commands` build runs, by system."""
    groups: dict[str, list[str]] = {}
    for system in entry.get("systems", SYSTEMS):
        settings = on_system(entry, system)
        if settings.get("build") != "commands" and settings.get("build") not in BUILD_SYSTEMS:
            continue
        tools = BUILD_SYSTEMS.get(settings["build"], []) + settings.get("commands", {}).get("tools", [])
        if system == "windows" and "sh" in tools:
            text = "The recipe needs `sh`, a Unix shell, so it does not build on Windows"
        else:
            text = ", ".join(
                code(t) + (f" ({TOOL_SOURCES[system, t]})" if (system, t) in TOOL_SOURCES else "") for t in tools
            )
        groups.setdefault(text, []).append(SYSTEM_NAMES[system])
    if not groups:
        return ""
    rows = ["| System | Programs |", "|---|---|", *(f"| {joined(names)} | {text} |" for text, names in groups.items())]
    return "### Programs your machine needs\n\nThe build runs these, and `mud` does not install them:\n\n" + "\n".join(rows)


def dependencies(lib: dict[str, Any]) -> str:
    by_deps: dict[tuple[str, ...], list[str]] = {}
    for system in SYSTEMS:
        if system in lib["deps"]:
            by_deps.setdefault(tuple(lib["deps"][system]), []).append(SYSTEM_NAMES[system])
    if not any(by_deps):
        return "In the measured builds it used no other library of the index." if by_deps else ""
    said = [
        (f"on {joined(names)} " if len(by_deps) > 1 else "")
        + (joined([library_link(d) for d in deps]) if deps else "none")
        for deps, names in by_deps.items()
    ]
    return f"Libraries it was built with, which `mud` builds first by itself: {'; '.join(said)}."


def how_it_is_built(lib: dict[str, Any]) -> str:
    entry, comments = lib["entry"], lib["comments"]
    parts = ["## How it is built"]
    general = [comments[k] for k in ("name", "version", "git", "tag", "rev", "url", "build", "sources", "commands", "subdir") if k in comments]
    general += [text for key, text in comments.items() if re.match(r"(commands|sources)\.", key) and key not in ("sources.defines", "sources.links")]
    parts.append(" ".join([build_sentence(entry), *(sentence(c) for c in general)]))
    if entry.get("options"):
        parts.append("It is configured with these options" + (f". {sentence(comments['options'])}" if "options" in comments else ":"))
        parts += options_text(entry["options"], comments, "")
    lines = setting_lines(entry, comments, "")
    if lines:
        parts.append("\n".join(lines))
    parts.append(dependencies(lib))
    for system in SYSTEMS:
        table = dict(entry.get(system, {}))
        extra = entry.get("sources", {}).get(system)
        if extra and "sources" not in table:
            table["sources"] = {k: v for k, v in extra.items() if k in ("defines", "links", "deps", "files")}
        if not table:
            continue
        parts.append(f"### On {SYSTEM_NAMES[system]}")
        said = []
        if "build" in table or "commands" in table or ("sources" in table and not extra):
            settings = on_system(entry, system)
            same = lib["build"] == "commands" == settings["build"]
            said.append("The commands are different here." if same else build_sentence(settings))
        elif extra and extra.get("files"):
            said.append(f"It also compiles {codes(extra['files'])}.")
        shown = ("", ".build", ".sources", ".commands", ".options", ".subdir")
        said += [sentence(comments[system + k]) for k in shown if system + k in comments]
        said += [sentence(comments[f"sources.{system}"])] if f"sources.{system}" in comments else []
        parts.append(" ".join(said))
        if table.get("options"):
            parts += options_text(table["options"], comments, f"{system}.")
        parts.append("\n".join(setting_lines(table, comments, f"{system}.")))
    parts.append(programs_needed(entry))
    return "\n\n".join(p for p in parts if p)


def library_page(lib: dict[str, Any]) -> tuple[str, list[tuple[str, str]]]:
    """A page's Markdown, and what follows it folded: (title, Markdown)."""
    lib = {**lib, "comments": {k: v.replace("<", "\\<") for k, v in lib["comments"].items()}}
    note = f"## Notes\n\n{lib['note']}" if lib["note"] else ""
    sections = [
        f"# {lib['title']}", facts(lib), what_to_type(lib), where_it_works(lib), note, example(lib), how_it_is_built(lib),
        "[All libraries](../libraries.md)",
    ]
    folded = [(f"`{path}`", fenced("toml", text)) for path, text in lib["recipe"]]
    for label, key in (("All `pkg-config` modules", "pkgconfig"), ("All headers and header folders", "headers")):
        if len(lib[key]) > LONG_LIST:
            folded.append((label, codes(lib[key])))
    return "\n\n".join(s for s in sections if s), folded


# ---------------------------------------------------------------------------
# Writing: the index
# ---------------------------------------------------------------------------

def search_record(lib: dict[str, Any]) -> dict[str, Any]:
    """What the index page finds a library by. A linker's library files are named otherwise than
    the packages that hold them (zlib's is libz), so `libraries` has each name with `lib` in front."""
    entry = lib["entry"]
    stems = [n.removesuffix("lib") if n != "lib" else n for n in [lib["name"], *lib["pkgconfig"]] if not n.startswith("lib")]
    aliases = entry.get("aliases", {})
    targets = [lib["target"], *entry.get("targets", []), *aliases, *aliases.values(), *lib["upstream_targets"]]
    return {
        "name": lib["name"],
        "version": lib["version"],
        "build": "commands" if lib["build"] in BUILD_SYSTEMS else lib["build"],
        "page": f"libraries/{lib['name']}.html",
        "about": lib["comments"].get("name", ""),
        "find": entry.get("find", []),
        "targets": list(dict.fromkeys(t for t in targets if t)),
        "pkgconfig": lib["pkgconfig"],
        "headers": lib["headers"],
        "libraries": list(dict.fromkeys(f"lib{s}" for s in stems if s)),
        "systems": {s: lib["systems"][s]["state"] for s in SYSTEMS},
    }


def summary(lib: dict[str, Any]) -> str:
    """One line for llms.txt."""
    said = [lib["version"], f"find_package({lib['find_name']})"]
    if lib["target"]:
        said.append(f"target {lib['target']}")
    works = [SYSTEM_NAMES[s] for s in SYSTEMS if lib["systems"][s]["state"] == "pass"]
    said.append(f"works on {', '.join(works)}" if works else "not measured to work on any system")
    return "; ".join(said)


def index_page(libraries: list[dict[str, Any]]) -> str:
    lines = [
        "# Library index",
        "",
        f"The {len(libraries)} libraries `mud add` knows by name. The results are the newest of the Library "
        "Corpus for each library as the index has it now; each library's page names the run.",
        "",
        "| Library | Version | Build | Linux | macOS | Windows |",
        "|---|---|---|---|---|---|",
    ]
    for lib in libraries:
        states = " | ".join(STATE_LABELS[lib["systems"][s]["state"]] for s in SYSTEMS)
        lines.append(f"| [{lib['name']}](libraries/{lib['name']}.md) | {lib['version']} | {code(lib['build'])} | {states} |")
    return "\n".join(lines) + "\n"
