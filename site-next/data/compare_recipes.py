#!/usr/bin/env python3
"""Writes data/recipe-sizes.json: how much is written to describe one library in the mud index, in
vcpkg and in Conan Center.

  git clone --depth 1 --filter=blob:none --no-checkout https://github.com/microsoft/vcpkg
  (cd vcpkg && git sparse-checkout set --no-cone '/ports/*/portfile.cmake' '/ports/*/vcpkg.json' && git checkout)
  git clone --depth 1 --filter=blob:none --no-checkout https://github.com/conan-io/conan-center-index
  (cd conan-center-index && git sparse-checkout set --no-cone '/recipes/*/config.yml' \\
      '/recipes/*/*/conanfile.py' '/recipes/*/*/conandata.yml' && git checkout)
  python3 data/compare_recipes.py vcpkg conan-center-index

Without folders it counts the recipes of mud again and keeps the other two columns as they are.

What is counted, for each library that all three have: the lines that are neither blank nor only a
comment, of

  mud          library.toml, and the source.toml of the newest version
  vcpkg        portfile.cmake and vcpkg.json of the port
  Conan        conanfile.py and conandata.yml of the folder with the newest version

Left out everywhere: patches, build files a recipe brings along, test packages and programs, usage
texts, and the catalogues' own version lists. A conandata.yml describes every version its folder
still offers, where the others hold one: only the part of the newest version is counted (`conan`),
and the file as it stands is kept beside it (`conan_all`). A line of TOML can hold more than one of
CMake, so the characters that are not white space are counted as well.

Libraries are the same when their recipes fetch the same upstream repository, or have the same name
and one of them fetches an archive. What that rule gets wrong is corrected by hand below.
"""

from __future__ import annotations

from datetime import date
import io
import json
from pathlib import Path
import re
import subprocess
import sys
import tokenize
import tomllib
from typing import Any

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from settings import INDEX, INDEX_URL, TOOL  # noqa: E402
import library  # noqa: E402  (the mud index's own reader)

VCPKG, CONAN = "https://github.com/microsoft/vcpkg", "https://github.com/conan-io/conan-center-index"
# Same library, another name, and the repositories alone do not say so.
SAME = {
    "basis_universal": ("basisu", "libbasisu"),
    "minizip": ("minizip-ng", "minizip-ng"),
    "msgpack-cxx": ("msgpack", "msgpack-cxx"),
}
# Not the same thing in all three, so not compared.
APART = {
    "boost": "vcpkg has a port for each of Boost's libraries",
    "poly2tri": "Conan Center has another fork of it",
    "sdl2_mixer": "Conan Center's newest is the one for SDL 3",
    "qt": "Conan Center has one recipe for all of Qt's modules",
}


# Drawn on the landing page, line by line: close to the median in all three.
SHOWN = "zlib"


def plain(name: str) -> str:
    return re.sub(r"[^a-z0-9]", "", name.lower())


def repositories(text: str) -> set[str]:
    hosts = r"(github\.com|gitlab\.[\w.-]+|bitbucket\.org|codeberg\.org)[/:]([\w.-]+)/([\w.-]+)"
    return {f"{h}/{o}/{r}".lower().removesuffix(".git").rstrip(".") for h, o, r in re.findall(hosts, text)}


def size(lines: list[str]) -> list[int]:
    return [len(lines), sum(len(re.sub(r"\s", "", line)) for line in lines)]


def written(text: str) -> list[str]:
    """The lines of CMake, TOML, YAML or JSON that are not blank and not only a comment."""
    text = re.sub(r"#\[(=*)\[.*?\]\1\]", "", text, flags=re.S)
    return [line for line in text.splitlines() if line.strip() and not line.lstrip().startswith("#")]


def written_python(text: str) -> list[str]:
    rows: set[int] = set()
    skipped = {tokenize.COMMENT, tokenize.NL, tokenize.NEWLINE, tokenize.INDENT, tokenize.DEDENT, tokenize.ENDMARKER}
    for token in tokenize.generate_tokens(io.StringIO(text).readline):
        if token.type not in skipped:
            rows.update(range(token.start[0], token.end[0] + 1))
    return [line for i, line in enumerate(text.splitlines(), 1) if i in rows and line.strip()]


def number(version: str) -> tuple:
    """Newest first by the numbers in a version; a word such as `cci` counts below any number."""
    return tuple((1, int(p)) if p.isdigit() else (0, 0) for p in re.split(r"[.\-_+]", version))


def newest(recipe: Path) -> tuple[str, Path] | None:
    """The newest version of a Conan recipe and its folder. config.yml is a list of these pairs."""
    text = (recipe / "config.yml").read_text(encoding="utf-8")
    pairs = re.findall(r"^  [\"']?([^\"'\s:#][^\"':\n]*)[\"']?:\s*\n\s+folder:\s*[\"']?([^\"'\s]+)", text, re.M)
    pairs = [(v, recipe / f) for v, f in pairs if (recipe / f / "conanfile.py").is_file()]
    return max(pairs, key=lambda pair: number(pair[0])) if pairs else None


def of_version(lines: list[str], version: str) -> list[str]:
    """The lines of a conandata.yml without what it says of other versions: under each key of the
    first column, the block of this version, or all of it when its keys are no versions."""
    kept: list[str] = []
    top: list[str] = []
    blocks: list[tuple[str, list[str]]] = []

    def close() -> None:
        mine = [b for name, b in blocks if name == version]
        versions = [name for name, _ in blocks if re.match(r"\d|cci|v\d", name)]
        kept.extend(top)
        for block in mine or ([] if versions else [b for _, b in blocks]):
            kept.extend(block)

    for line in lines:
        key = re.match(r"^  [\"']?([^\"'\s][^\"':]*)[\"']?:", line)
        if not line.startswith(" "):
            close()
            top, blocks = [line], []
        elif key:
            blocks.append((key.group(1), [line]))
        elif blocks:
            blocks[-1][1].append(line)
        else:
            top.append(line)
    close()
    # A key such as `patches:` with nothing of this version under it is not needed for it.
    return [l for l, after in zip(kept, [*kept[1:], ""]) if l.startswith(" ") or after.startswith(" ") or not l.rstrip().endswith(":")]


def outline(lines: list[str]) -> list[list[int]]:
    """Where each line begins and how long it is: enough to draw a text's shape, not to read it."""
    return [[len(l) - len(l.lstrip()), len(l.strip())] for l in (line.expandtabs(4) for line in lines)]


def commit(folder: Path) -> dict[str, str]:
    said = subprocess.run(["git", "-C", str(folder), "log", "-1", "--format=%H %cs"], check=True, capture_output=True, text=True)
    sha, day = said.stdout.split()
    return {"commit": sha, "date": day}


def kind(entry: dict[str, Any]) -> str:
    """How mud builds it: cmake, sources, or commands, which here is any other build system."""
    build = entry.get("build", "cmake")
    return build if build in ("cmake", "sources") else "commands"


def write(head: dict[str, Any], rows: list[dict[str, Any]]) -> None:
    lines = [json.dumps(row, ensure_ascii=False) for row in rows]
    top = "{\n" + ",\n".join(f" {json.dumps(k)}: {json.dumps(v, ensure_ascii=False)}" for k, v in head.items())
    (HERE / "recipe-sizes.json").write_text(top + ',\n "libraries": [\n  ' + ",\n  ".join(lines) + "\n ]\n}\n", encoding="utf-8")
    print(f"{len(rows)} libraries in all three")


def ours(found: library.Library) -> list[str]:
    files = (found.folder / "library.toml", found.newest.folder / "source.toml")
    return [line for file in files for line in written(file.read_text(encoding="utf-8"))]


def count_ours_again() -> int:
    head = json.loads((HERE / "recipe-sizes.json").read_text(encoding="utf-8"))
    index = library.load_index(INDEX)
    rows = []
    for row in head.pop("libraries"):
        if found := index.get(row["name"]):
            entry = found.newest.entry
            rows.append({**row, "kind": kind(entry), "version": str(entry["version"]), "mud": size(ours(found))})
    head["mud"] = {"repository": INDEX_URL, **commit(INDEX)}
    head["shown"]["mud"] = outline(ours(index[SHOWN]))
    write(head, rows)
    return 0


def main(argv: list[str]) -> int:
    if not argv:
        return count_ours_again()
    if len(argv) != 2:
        raise SystemExit("usage: compare_recipes.py <vcpkg> <conan-center-index>")
    vcpkg, conan = (Path(a).resolve() for a in argv)

    ports, port_repos = {}, {}
    for folder in sorted((vcpkg / "ports").iterdir()):
        files = [folder / "portfile.cmake", folder / "vcpkg.json"]
        if all(f.is_file() for f in files):
            build, manifest = (f.read_text(encoding="utf-8", errors="replace") for f in files)
            if "VCPKG_POLICY_EMPTY_PACKAGE" in build and "vcpkg_from_" not in build:
                continue  # a name that only points at other ports
            ports[folder.name] = [*written(build), *written(manifest)]
            github = re.findall(r"vcpkg_from_github\([^)]*?\bREPO\s+\"?([\w./-]+)", build)
            port_repos[folder.name] = repositories(build + json.dumps(json.loads(manifest).get("homepage", ""))) | {
                f"github.com/{r}".lower() for r in github
            }
    recipes, recipe_repos = {}, {}
    for folder in sorted((conan / "recipes").iterdir()):
        found = newest(folder) if (folder / "config.yml").is_file() else None
        if found:
            version, files = found
            build = (files / "conanfile.py").read_text(encoding="utf-8")
            data = files / "conandata.yml"
            text = data.read_text(encoding="utf-8") if data.is_file() else ""
            code = written_python(build)
            recipes[folder.name] = {
                "version": version, "folder": files.name,
                "one": [*code, *of_version(written(text), version)], "all": [*code, *written(text)],
            }
            recipe_repos[folder.name] = repositories(text + "".join(re.findall(r"homepage\s*=.*", build)))

    listed = tomllib.loads((TOOL / "corpus" / "libraries.toml").read_text(encoding="utf-8"))["library"]
    known = {lib["name"]: (lib.get("vcpkg_port") or "", (lib.get("conan_reference") or "").split("/")[0]) for lib in listed}

    def match(name: str, own: set[str], theirs: dict[str, set[str]], given: str) -> str | None:
        if given in theirs:
            return given
        same = [other for other in theirs if plain(other) == plain(name)]
        shared = [other for other, repos in theirs.items() if repos & own]
        both = [other for other in same if other in shared]
        return next(iter(both or same or (shared if len(shared) == 1 else [])), None)

    rows, only = [], {"vcpkg": 0, "conan": 0}
    for name, found in library.load_index(INDEX).items():
        entry = found.newest.entry
        own = repositories(" ".join([entry.get("git", ""), entry.get("url", ""), *entry.get("repositories", [])]))
        given = SAME.get(name) or known.get(name, ("", ""))
        port, recipe = match(name, own, port_repos, given[0]), match(name, own, recipe_repos, given[1])
        only["vcpkg"] += port is not None
        only["conan"] += recipe is not None
        if port and recipe and name not in APART:
            theirs = recipes[recipe]
            rows.append(
                {
                    "name": name, "kind": kind(entry), "version": str(entry["version"]),
                    "port": port, "recipe": recipe, "folder": theirs["folder"], "conan_version": theirs["version"],
                    "mud": size(ours(found)), "vcpkg": size(ports[port]),
                    "conan": size(theirs["one"]), "conan_all": size(theirs["all"]),
                }
            )
    head = {
        "measured": date.today().isoformat(),
        "mud": {"repository": INDEX_URL, **commit(INDEX)},
        "vcpkg": {"repository": VCPKG, **commit(vcpkg), "libraries": only["vcpkg"]},
        "conan": {"repository": CONAN, **commit(conan), "libraries": only["conan"]},
        "apart": APART,
        "shown": {"name": SHOWN, "mud": outline(ours(library.load_index(INDEX)[SHOWN])),
                  "vcpkg": outline(ports[SHOWN]), "conan": outline(recipes[SHOWN]["one"])},
    }
    write(head, rows)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
