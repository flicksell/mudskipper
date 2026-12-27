#!/usr/bin/env python3
"""Does `mud add` move a library from the machine to the store? For projects that `mud build`
builds with the machine's libraries: build, add one index library the project took from the
machine, build again, and look at what the build then links. Linux only.

    python3 tests/sweep/moved.py --mud mud-bin/mud --file tests/sweep/held-out-2.toml \\
        --work /s/w --out out PROJECT...

Which libraries: of those `mud status` offers a `mud add` for after the first build, the first and
the last by name. Each is tried on its own, in the clone without the other's mud.toml.

After an add whose build stops, what the message leaves the user: whether its help names `mud
remove` of the added library, and whether the project builds again after that.

What the program links is read here from the link lines of build.ninja and from the ELF files,
and not taken from mud's own report, which is shown beside it.
"""

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run as sweep  # noqa: E402

LIBRARY = re.compile(r"^(?:lib)?(.+?)\.(?:a|so(?:\.[0-9.]+)?|lib)$")
OFFERED = re.compile(r"not isolated\s+mud add (\S+)\s*$", re.M)
COUNT = re.compile(r"Using (\d+) packages? from this machine")


def stem(name: str) -> str | None:
    match = LIBRARY.match(os.path.basename(name))
    return match.group(1) if match else None


def needed(file: Path) -> list[str]:
    shown = subprocess.run(["readelf", "-d", str(file)], capture_output=True, text=True).stdout
    return re.findall(r"\(NEEDED\).*\[(.+?)\]", shown)


def linked(build: Path, store: Path, package: str) -> dict:
    """The libraries of `package` in the link lines of the build: the files of its store entry, and
    others of the same name; and the programs whose own list of shared libraries has one."""
    entries = [e for e in store.glob(f"{package}-*") if re.fullmatch(
        re.escape(package) + r"-[0-9a-f]{16}", e.name) and (e / ".mud-meta.json").exists()]
    names = {stem(f.name) for e in entries for f in (e / "lib").glob("*") if stem(f.name)}
    result = {"entries": len(entries), "store": [], "machine": [], "programs": 0,
              "needs_machine": [], "headers": False}
    text = (build / "build.ninja").read_text(encoding="utf-8", errors="replace")
    for block in re.split(r"^build ", text, flags=re.M)[1:]:
        output = block.split(":", 1)[0].split(" ")[0]
        values = dict(line[2:].split(" = ", 1) for line in block.splitlines()
                      if line.startswith("  ") and " = " in line)
        # One that ends in `/.` mud put there itself.
        result["headers"] |= any(word.startswith(f"{e}/") and not word.endswith("/.")
                                 for e in entries for word in values.get("INCLUDES", "").split())
        words = values.get("LINK_LIBRARIES", "").split()
        folders = [w[2:] for w in (
            values.get("LINK_FLAGS", "") + " " + values.get("LINK_PATH", "")).split() + words if w[:2] == "-L"]
        ours = False
        for word in words:
            if word.startswith("-l"):  # the first folder that has it, as the linker does
                word = next((str(f) for d in folders for f in (
                    Path(d) / f"lib{word[2:]}.so", Path(d) / f"lib{word[2:]}.a") if f.exists()), word)
            name = word[2:] if word.startswith("-l") else stem(word)
            if any(word.startswith(f"{e}/") for e in entries):
                ours = True
                result["store"].append(os.path.basename(word))
            elif name in names and word.startswith(("/", "-l")):
                result["machine"].append(word)
        if words and (file := build / output).is_file():
            result["programs"] += ours
            result["needs_machine"] += [f"{output}: {n}" for n in needed(file) if stem(n) in names]
    for key in ("store", "machine", "needs_machine"):
        result[key] = sorted(set(result[key]))
    return result


def verdict(trial: dict) -> str:
    links = trial.get("links")
    if not links:
        return "-"
    if links["machine"] or links["needs_machine"]:
        return "both" if links["store"] else "no, the machine's"
    if links["store"]:
        return "yes"
    return "yes, its headers" if links["headers"] else "neither"


def one(project: dict, mud: str, work: Path, out: Path) -> dict:
    name = project["name"]
    result = {"name": name, "count": None, "offered": [], "trials": [], "note": ""}
    log = out / f"{name}.log"
    log.unlink(missing_ok=True)
    home = work / name
    sweep.remove_tree(home)
    home.mkdir(parents=True)
    src = home / name
    cap = project.get("cap", sweep.CAP_MINUTES[project["size"]]) * 60
    say = lambda text: print(f"[{name}] {text}", flush=True)

    say("cloning")
    if not sweep.clone(project["repo"], project, src, project.get("submodules", True), log,
                       time.monotonic() + 3600):
        result["note"] = "clone failed"
        return result
    for extra in project.get("fetch", []):
        sweep.clone(extra["repo"], extra, (src / extra["path"]).resolve(), False, log,
                    time.monotonic() + 3600)
    folder = src / project.get("root", ".")
    exported = home / "env"
    env = dict(os.environ, SWEEP_ENV=exported.as_posix())
    for command in project.get("setup", {}).get("linux", []):
        if sweep.run(["bash", "-ec", command], folder, log, sweep.SETUP_CAP_S,
                     sweep.setup_environment(exported, env))["exit"] != 0:
            result["note"] = f"setup failed: {command[:120]}"
            return result
    env = sweep.setup_environment(exported, env)
    store = Path(env["MUD_HOME"]) / "store"
    build = folder / ".mud" / "build" / ("release" if project.get("release") else "dev")
    release = ["--release"] if project.get("release") else []

    def fresh():
        sweep.remove_tree(folder / ".mud")
        for file in ("mud.toml", "mud.lock"):
            (folder / file).unlink(missing_ok=True)
        if project.get("options"):
            sweep.write_manifest(folder, project, False)

    def built() -> tuple[bool, str]:
        mark = log.stat().st_size
        ok = sweep.run([mud, "build", *release], folder, log, cap, env)["exit"] == 0
        return ok, sweep.read(log, mark)

    def status() -> str:
        return subprocess.run([mud, "status"], cwd=folder, env=env, capture_output=True,
                              text=True).stdout

    fresh()
    say("mud build")
    ok, text = built()
    if not ok:
        result["note"] = "does not build before the add: " + sweep.first_error(text)[:300]
        return result
    counted = COUNT.search(text)
    result["count"] = int(counted.group(1)) if counted else 0
    shown = status()
    say("status before\n" + shown)
    result["offered"] = sorted(set(OFFERED.findall(shown)))
    # What each trial starts from: the project as this build left it, which is what `mud add` reads.
    kept = home / "as-built"
    shutil.copytree(folder / ".mud", kept, symlinks=True)
    for package in dict.fromkeys(result["offered"][:1] + result["offered"][-1:]):
        trial = {"package": package, "builds": False, "count": None, "warnings": [], "row": "",
                 "error": "", "links": None, "way_back": None, "back": None}
        result["trials"].append(trial)
        fresh()
        shutil.copytree(kept, folder / ".mud", symlinks=True)
        say(f"mud add {package}")
        added = sweep.run([mud, "add", package], folder, log, 600, env)
        if added["exit"] != 0:
            trial["error"] = "mud add failed"
            continue
        ok, text = built()
        trial["builds"] = ok
        trial["warnings"] = re.findall(r"^warning: (.*is in mud\.toml.*)$", text, re.M)
        if not ok:
            trial["error"] = " | ".join(
                l.strip() for l in text.splitlines()
                if re.match(r"\s*(error|help|Missing)\b", l))[:900] or sweep.first_error(text)[:300]
            say(f"failed: {trial['error']}\n" + "\n".join(text.splitlines()[-60:]))
            trial["way_back"] = f"mud remove {package}`" in trial["error"]
            if trial["way_back"]:
                say(f"mud remove {package}")
                removed = sweep.run([mud, "remove", package], folder, log, 600, env)
                trial["back"] = removed["exit"] == 0 and built()[0]
            continue
        counted = COUNT.search(text)
        trial["count"] = int(counted.group(1)) if counted else 0
        shown = status()
        trial["row"] = next((l for l in shown.splitlines() if l.split()[:1] == [package]), "")
        trial["links"] = linked(build, store, package)
        say(json.dumps(trial, indent=1))
        say("status after\n" + shown)
        if verdict(trial) != "yes":  # what its checks said
            for file in (build / "CMakeFiles" / "CMakeConfigureLog.yaml", build / "build.ninja"):
                if file.exists():
                    shutil.copy(file, out / f"{name}-{package}-{file.name}")
    fresh()
    sweep.remove_tree(kept)
    return result


def returned(trial: dict) -> str:
    if trial["builds"]:
        return "-"
    if not trial.get("way_back"):
        return "no way back named"
    return "yes" if trial["back"] else "no"


def table(results: list[dict]) -> str:
    lines = ["| Project | From the machine | Added | Builds | Links the store's copy | Then from the "
             "machine | Builds after `mud remove` | mud says |", "|---|---:|---|---|---|---:|---|---|"]
    for r in results:
        if not r["trials"]:
            lines.append(f"| {r['name']} | {r['count'] if r['count'] is not None else '-'} | - | - "
                         f"| - | - | - | {sweep.cell(r['note'] or 'no index library in its rows')} |")
        for t in r["trials"]:
            says = "; ".join(t["warnings"]) or t["error"] or " ".join(t["row"].split())
            lines.append(f"| {r['name']} | {r['count']} | `{t['package']}` | "
                         f"{'yes' if t['builds'] else 'no'} | {verdict(t)} | "
                         f"{t['count'] if t['count'] is not None else '-'} | {returned(t)} | "
                         f"{sweep.cell(says)} |")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mud")
    parser.add_argument("--file", type=Path, action="append", help="a list of projects; may be repeated")
    parser.add_argument("--cap", type=int, help="minutes for one build, in place of the list's")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--merge", type=Path, help="a folder of results: print them as one table")
    parser.add_argument("projects", nargs="*")
    args = parser.parse_args()
    if args.merge:
        results = [json.loads(f.read_text(encoding="utf-8")) for f in args.merge.rglob("*.json")]
        order = {name: i for i, name in enumerate(args.projects)}
        results.sort(key=lambda r: order.get(r["name"], len(order)))
        args.out.write_text(table(results), encoding="utf-8")
        print(table(results))
        return 0
    projects = {p["name"]: p for file in args.file or [sweep.HERE / "held-out-2.toml"]
                for p in sweep.load_projects(file)}
    args.out.mkdir(parents=True, exist_ok=True)
    mud = str(Path(args.mud).resolve())
    for name in args.projects:
        project = dict(projects[name], **({"cap": args.cap} if args.cap else {}))
        result = one(project, mud, args.work.resolve(), args.out.resolve())
        (args.out / f"{name}.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
        print(table([result]), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
