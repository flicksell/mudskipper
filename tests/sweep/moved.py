#!/usr/bin/env python3
"""Does `mud add` move a library from the machine to the store? For projects that `mud build`
builds with the machine's libraries: build, add one index library the project took from the
machine, build again, and look at what the build then links.

    python3 tests/sweep/moved.py --mud mud-bin/mud --file tests/sweep/held-out-2.toml \\
        --work /s/w --out out PROJECT...

Which libraries: of those `mud status` offers a `mud add` for after the first build, the first and
the last by name. Each is tried on its own, in the clone without the other's mud.toml.

With --every: all of them, and those the project declares with FetchContent, one after another by
name, as someone moves a project over. Each stays moved while the next one is tried; one that stops
is taken back, but first what its error says is done: another `mud add`, Meson installed,
or the library built as a shared one. After each step the project's tests and program run (when they did before the first).
At the end the last is taken back, then all the others, with a build after each.

After an add whose build stops, what the message leaves the user: whether its help names `mud
remove` of the added library, and whether the project builds again after that.

What the program links is read here from the link lines of build.ninja and from the programs (not
from those of Windows, which name DLLs), and not taken from mud's own report, which is shown beside it.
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

LIBRARY = re.compile(r"^(?:lib)?(.+?)(?:\.[0-9.]+)?\.(?:a|so(?:\.[0-9.]+)?|lib|dylib|tbd)$", re.I)
OFFERED = re.compile(r"not isolated\s+mud add (\S+)\s*$", re.M)
DECLARED = re.compile(r"^(\S+)\s+FetchContent\b", re.M)
COUNT = re.compile(r"Using (\d+) packages? from this machine")
# Hours to build, on a machine that has them ready made.
TOO_LONG = re.compile(r"^(qt.*|llvm|opencv)$")


def stem(name: str) -> str | None:
    match = LIBRARY.match(re.split(r"[/\\]", name)[-1])
    if not match:
        return None
    if not name.lower().endswith(".lib"):
        return match.group(1)
    # Visual C++'s: SDL2-staticd.lib of the one is SDL2d.lib of the other.
    return re.sub(r"[-_]?(static|s)?d?$", "", match.group(1).lower()) or match.group(1).lower()


def needed(file: Path) -> list[str]:
    if sys.platform == "win32":
        return []
    if sys.platform == "darwin":
        shown = subprocess.run(["otool", "-L", str(file)], capture_output=True, text=True).stdout
        return re.findall(r"^\t(\S+) \(", shown, re.M)
    shown = subprocess.run(["readelf", "-d", str(file)], capture_output=True, text=True).stdout
    return re.findall(r"\(NEEDED\).*\[(.+?)\]", shown)


def linked(build: Path, store: Path, package: str) -> dict:
    """The libraries of `package` in the link lines of the build: the files of its store entry, and
    others of the same name; and the programs whose own list of shared libraries has one."""
    entries = [e for e in store.glob(f"{package}-*") if re.fullmatch(
        re.escape(package) + r"-[0-9a-f]{16}", e.name) and (e / ".mud-meta.json").exists()]
    names = {stem(f.name) for e in entries for f in (e / "lib").glob("*") if stem(f.name)}
    places = [e.as_posix() + "/" for e in entries]
    result = {"entries": len(entries), "store": [], "machine": [], "programs": 0,
              "needs_machine": [], "headers": False}
    text = (build / "build.ninja").read_text(encoding="utf-8", errors="replace")
    if os.name == "nt":
        text = text.replace("$:", ":").replace("\\", "/")
    for block in re.split(r"^build ", text, flags=re.M)[1:]:
        output = block.split(":", 1)[0].split(" ")[0]
        values = dict(line[2:].split(" = ", 1) for line in block.splitlines()
                      if line.startswith("  ") and " = " in line)
        # One that ends in `/.` mud put there itself.
        result["headers"] |= any(place in word and not word.endswith("/.")
                                 for place in places for word in values.get("INCLUDES", "").split())
        words = values.get("LINK_LIBRARIES", "").split()
        folders = [w[2:] for w in (
            values.get("LINK_FLAGS", "") + " " + values.get("LINK_PATH", "")).split() + words if w[:2] == "-L"]
        ours = False
        for word in words:
            if word.startswith("-l"):  # the first folder that has it, as the linker does
                word = next((str(f) for d in folders for f in (
                    Path(d) / f"lib{word[2:]}.so", Path(d) / f"lib{word[2:]}.a") if f.exists()), word)
            name = word[2:] if word.startswith("-l") else stem(word)
            if any(word.startswith(place) for place in places):
                ours = True
                result["store"].append(os.path.basename(word))
            elif name in names and (word.startswith("-l") or os.path.isabs(word)):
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


def one(project: dict, mud: str, work: Path, out: Path, system: str, every: float) -> dict:
    """The trials of one project; with `every`, that many minutes for the moves of every library."""
    name = project["name"]
    result = {"name": name, "count": None, "offered": [], "trials": [], "note": "",
              "system": system}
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
    bash = shutil.which("bash") or "bash"
    for command in project.get("setup", {}).get(system, []):
        if sweep.run([bash, "-ec", command], folder, log, sweep.SETUP_CAP_S,
                     sweep.setup_environment(exported, env))["exit"] != 0:
            result["note"] = f"setup failed: {command[:120]}"
            return result
    env = sweep.setup_environment(exported, env)
    if system == "macos":  # not a new Homebrew at every step
        env["HOMEBREW_NO_AUTO_UPDATE"] = "1"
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
        shown = subprocess.run([mud, "status"], cwd=folder, env=env, capture_output=True,
                               text=True, encoding="utf-8", errors="replace")
        if shown.returncode != 0:
            say("mud status: " + shown.stderr)
        return shown.stdout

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
    if every:
        move_every(project, mud, folder, log, cap, env, store, build, result, built, status, say,
                   release, every, out)
        return result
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


def move_every(project, mud, folder, log, cap, env, store, build, result, built, status, say,
               release, minutes, out) -> None:
    """The moves of --every, into `result`."""
    names = sweep.index_names()
    end = time.monotonic() + minutes * 60

    def checks() -> dict:
        """What the project's own tests and its program say."""
        said = {}
        # Tests that do not all pass, or do not end, before the first move say little after it.
        if project.get("tests", True) and result.get("checks", {}).get("test", "pass") == "pass":
            mark = log.stat().st_size
            tested = sweep.run([mud, "test", *release], folder, log, 5 * 60, env)
            text = sweep.read(log, mark)
            said["test"] = sweep.test_outcome(tested, "Testing no tests" in text)
            said.update(sweep.ctest_counts(text))
        if project.get("run"):
            ran = sweep.run([mud, "-q", "run", *release, *project["run"]], folder, log,
                            sweep.RUN_CAP_S, env)
            said["run"] = "pass" if ran["exit"] in project.get("run_ok", [0]) else "fail"
        return said

    def worse(said: dict) -> str:
        before = {} if "test" not in said else result["checks"]
        if before.get("test") == "pass" and said.get("test") != "pass" or \
                said.get("passed", 0) < before.get("passed", 0):
            return f"tests: {said.get('passed', said.get('test'))}, before {before.get('passed', 'pass')}"
        if result["checks"].get("run") == "pass" and said.get("run") != "pass":
            return "its program does not run"
        return ""

    def advised(text: str) -> str:
        """Does what the error says goes on, and says what that was."""
        shared = re.search(r"needs `([^`]+)` as a shared library: set", text)
        if shared:
            file = folder / "mud.toml"
            old = file.read_text(encoding="utf-8")
            new = re.sub(rf'^{re.escape(shared.group(1))} = ("[^"]*")$',
                         rf"{shared.group(1)} = {{ version = \1, options = {{ BUILD_SHARED_LIBS = true }} }}",
                         old, flags=re.M)
            file.write_text(new, encoding="utf-8")
            return f"{shared.group(1)} shared" if new != old else ""
        if re.search(r"needs `meson`[^,]*, (which is not installed|and )", text):
            pip = [sys.executable, "-m", "pip", "install", "-q", "meson"]
            done = sweep.run(pip, folder, log, 600, env)["exit"] == 0 or sweep.run(
                [*pip, "--break-system-packages"], folder, log, 600, env)["exit"] == 0
            return "installing meson" if done else ""
        for package in sweep.ADD_HELP.findall(text)[-1:]:
            if package not in dependencies() and sweep.run(
                    [mud, "add", package], folder, log, 600, env)["exit"] == 0:
                return f"mud add {package}"
        return ""

    def dependencies() -> list[str]:
        file = folder / "mud.toml"
        if not file.exists():
            return []
        return list(sweep.tomllib.loads(file.read_text(encoding="utf-8")).get("dependencies", {}))

    result["checks"] = checks()  # as they are before any move
    say(f"before any move: {result['checks']}")
    tried: set[str] = set()
    moved: list[str] = []
    while True:
        shown = status()
        offered = set(OFFERED.findall(shown))
        declared = {names[n.lower()] for n in DECLARED.findall(shown) if n.lower() in names}
        result["offered"] = sorted(set(result["offered"]) | offered | declared)
        left = sorted((offered | declared) - tried - set(dependencies()))
        if not left:
            break
        package = left[0]
        tried.add(package)
        trial = {"package": package, "declared": package not in offered, "builds": False,
                 "count": None, "warnings": [], "row": "", "error": "", "links": None,
                 "way_back": None, "back": None, "along": [], "seconds": 0, "worse": ""}
        result["trials"].append(trial)
        if TOO_LONG.match(package):
            trial["error"] = "not tried: hours to build"
            continue
        if time.monotonic() > end:
            trial["error"] = "not tried: no time left"
            continue
        say(f"mud add {package}")
        had = set(dependencies())
        started, mark = time.monotonic(), log.stat().st_size
        added = sweep.run([mud, "add", package], folder, log, 600, env)
        if added["exit"] != 0:
            trial["error"] = "mud add: " + sweep.first_error(sweep.read(log, mark))[:600]
            say(trial["error"])
            trial["way_back"] = trial["back"] = set(dependencies()) == had
            continue
        trial["along"] = sorted(set(dependencies()) - had - {package})
        ok, text = built()
        trial["advice"] = []
        while not ok and len(trial["advice"]) < 3:
            trial["stopped"] = (sweep.mud_error(text)[0] + "; help: " + sweep.mud_error(text)[1])[:900]
            done = advised(text)
            if not done or done in trial["advice"]:
                break
            say(f"as the error says: {done}")
            trial["advice"].append(done)
            ok, text = built()
        trial["seconds"] = round(time.monotonic() - started)
        trial["warnings"] = re.findall(r"^warning: (.*is in mud\.toml.*)$", text, re.M)
        if ok:
            trial["checks"] = checks()
            trial["worse"] = worse(trial["checks"])
            trial["builds"] = not trial["worse"]
            counted = COUNT.search(text)
            trial["count"] = int(counted.group(1)) if counted else 0
            trial["row"] = next((l for l in status().splitlines() if l.split()[:1] == [package]), "")
            trial["links"] = linked(build, store, package)
            trial["error"] = trial["worse"]
        else:
            trial["error"] = " | ".join(
                l.strip() for l in text.splitlines()
                if re.match(r"\s*(error|help|Missing)\b", l))[:1200] or sweep.first_error(text)[:300]
            trial["first"] = sweep.first_error(text)[:600]
            trial["way_back"] = f"mud remove {package}`" in trial["error"]
            for file in (build / "CMakeCache.txt", build / "build.ninja",
                         folder / ".mud" / "toolchain" / "dev-first.cmake"):
                if file.exists():
                    shutil.copy(file, out / f"{project['name']}-{package}-{file.name}")
        say(json.dumps(trial, indent=1) + ("" if ok else "\n" + "\n".join(text.splitlines()[-60:])))
        if trial["builds"]:
            moved.append(package)
            continue
        added = [d for d in dependencies() if d not in had and d != package]
        removed = [sweep.run([mud, "remove", name], folder, log, 600, env)["exit"]
                   for name in [package, *added] if name in dependencies()]
        trial["back"] = not any(removed) and built()[0]
        if not trial["back"]:
            result["note"] = f"does not build again without {package}"
            break
    # The steps back.
    result["back"] = []
    for step in (moved[-1:], moved[:-1]):
        if not step or result["note"]:
            continue
        removed = all(sweep.run([mud, "remove", package], folder, log, 600, env)["exit"] == 0
                      for package in step if package in dependencies())
        ok, text = built() if removed else (False, "")
        counted = COUNT.search(text)
        result["back"].append({"packages": step, "builds": ok,
                               "count": int(counted.group(1)) if counted else 0,
                               "error": "" if ok else sweep.first_error(text)[:600]})
        say(f"back without {', '.join(step)}: {result['back'][-1]}")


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


def moves_table(results: list[dict]) -> str:
    """The table of --every."""
    lines = []
    for system in sorted({r["system"] for r in results}):
        here = [r for r in results if r["system"] == system]
        trials = [t for r in here for t in r["trials"] if not t["error"].startswith("not tried")]
        built = sum(t["builds"] for t in trials)
        lines += [f"### {system}: {built} of {len(trials)} moves build, in "
                  f"{sum(bool(r['trials']) for r in here)} projects", "",
                  "| Project | Checks | Move | Builds | Links the store's copy | Then from the machine "
                  "| Builds after `mud remove` | Seconds | Says |",
                  "|---|---|---|---|---|---:|---|---:|---|"]
        for r in here:
            said = ", ".join(f"{k} {v}" for k, v in r.get("checks", {}).items())
            if not r["trials"]:
                lines.append(f"| {r['name']} | {said} | - | - | - | {r['count']} | - | - | "
                             f"{sweep.cell(r['note'] or 'nothing to move')} |")
            for t in r["trials"]:
                says = t["error"] or (t.get("stopped") if t.get("advice") else "") or "; ".join(t["warnings"]) or " ".join(t["row"].split())
                name = f"`{t['package']}`" + "".join(f" +`{a}`" for a in t.get("along", []))
                lines.append(
                    f"| {r['name']} | {said} | {name}{' (declared)' if t.get('declared') else ''} | "
                    f"{'yes' if t['builds'] else 'no'}"
                    f"{', after ' + ', '.join(t['advice']) if t.get('advice') else ''} | "
                    f"{verdict(t)} | {t['count'] if t['count'] is not None else '-'} | "
                    f"{'-' if t['builds'] or t['back'] is None else 'yes' if t['back'] else 'no'} | "
                    f"{t.get('seconds', '')} | {sweep.cell(says)} |")
            for b in r.get("back", []):
                lines.append(f"| {r['name']} | | back: {', '.join(b['packages'])} | "
                             f"{'yes' if b['builds'] else 'no'} | | {b['count']} | | | "
                             f"{sweep.cell(b['error'])} |")
        lines.append("")
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mud")
    parser.add_argument("--file", type=Path, action="append", help="a list of projects; may be repeated")
    parser.add_argument("--cap", type=int, help="minutes for one build, in place of the list's")
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--merge", type=Path, help="a folder of results: print them as one table")
    parser.add_argument("--system", choices=sweep.SYSTEMS, default="linux")
    parser.add_argument("--every", type=float, default=0, metavar="MINUTES",
                        help="move every library, one after another; no new move after this time")
    parser.add_argument("projects", nargs="*")
    args = parser.parse_args()
    if args.merge:
        results = [json.loads(f.read_text(encoding="utf-8")) for f in args.merge.rglob("*.json")]
        order = {name: i for i, name in enumerate(args.projects)}
        results.sort(key=lambda r: order.get(r["name"], len(order)))
        text = moves_table(results) if any("checks" in r for r in results) else table(results)
        args.out.write_text(text, encoding="utf-8")
        print(text)
        return 0
    projects = {p["name"]: p for file in args.file or [sweep.HERE / "held-out-2.toml"]
                for p in sweep.load_projects(file)}
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    args.out.mkdir(parents=True, exist_ok=True)
    mud = str(Path(args.mud).resolve())
    for name in args.projects:
        project = dict(projects[name], **({"cap": args.cap} if args.cap else {}))
        result = one(project, mud, args.work.resolve(), args.out.resolve(),
                     args.system, args.every)
        (args.out / f"{name}.json").write_text(json.dumps(result, indent=1), encoding="utf-8")
        print(moves_table([result]) if args.every else table([result]), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
