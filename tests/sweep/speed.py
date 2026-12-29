#!/usr/bin/env python3
"""Times `mud` beside plain CMake on real projects: what a developer waits for.

    speed.py --mud <label>=<mud> [--mud ...] --system <s> --work <dir> --out <dir> <name>...
    speed.py --merge <dir>... --out <dir>         one table of what several jobs measured
    speed.py --profile <trace.json>               where a configure spent its time

Each project (PROJECTS below; described in the lists of run.py) is cloned once and copied for
plain CMake and for each `mud`, which all use the CMake and Ninja that mud downloads and the same
compiler. Each step is repeated in turns, plain CMake first, and the median counts:

  configure     from no build folder until Ninja starts
  full build    configure and build from no build folder
  nothing       a build with nothing to do; `cold`: after the system dropped its file cache
  source        a build after one source file was touched
  cmake         a build after a CMakeLists.txt below the top one was touched
  root          a build after a line was added to the top CMakeLists.txt
  status        `mud status`

For each `mud` a build is open, as with no mud.toml, and for the projects with `isolated` also
isolated, with libraries from the index. On Linux the programs' own time is sampled as well
(perf), and CMake says where a configure's went (--profiling-output).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import threading
import time
from collections import defaultdict
from pathlib import Path

import run as sweep

# list: the file that describes the project. options: more CMake options, for every build.
# isolated: systems on which it is also built isolated, with the libraries in `add`.
PROJECTS = {
    "llama.cpp": {"list": "projects.toml"},
    "openttd": {"list": "held-out.toml", "isolated": ["linux"],
                "add": ["zlib", "xz", "libpng", "curl", "sdl2", "freetype", "harfbuzz"]},
    # The tests and examples of these two are most of the build and nothing new to the configure.
    "mixxx": {"list": "held-out-2.toml", "options": {"BUILD_TESTING": False, "BUILD_BENCH": False}},
    "itk": {"list": "held-out-2.toml", "options": {"BUILD_TESTING": False, "BUILD_EXAMPLES": False}},
    "quantlib": {"list": "held-out-4.toml"},
    "stellarium": {"list": "held-out-4.toml"},
    "openmm": {"list": "held-out-4.toml"},
    "libheif": {"list": "held-out-4.toml"},
    "libdatachannel": {"list": "held-out-4.toml"},
}
REPEAT = 3
LONG_BUILD_S = 6 * 60  # a full build that takes longer is made once, and so are those of two muds
CONFIGURED = "-- Build files have been written to:"
NINJA_STEP = re.compile(r"^\[\d+/\d+\]")
CMAKE_STARTS = re.compile(r"cmake(\.exe)?['\"]? -S ")
NINJA_STARTS = re.compile(r"ninja(\.exe)?['\"]? (-j \d+ )?-v\b")  # as `mud -v` prints it


def timed(cmd: list[str], cwd: Path, log: Path, env: dict, stop_at: re.Pattern | None = None) -> dict:
    """Runs a command and notes when it printed each line that is no step of Ninja's. With
    `stop_at` it is stopped at the first line that matches."""
    started = time.perf_counter()
    kwargs = {"start_new_session": True} if os.name != "nt" else {
        "creationflags": subprocess.CREATE_NEW_PROCESS_GROUP}
    proc = subprocess.Popen(cmd, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **kwargs)
    guard = threading.Timer(100 * 60, sweep.kill_tree, [proc])
    guard.start()
    lines, stopped, steps_ended = [], None, None
    with open(log, "a", encoding="utf-8") as out:
        out.write(f"$ {' '.join(map(str, cmd))}\n")
        for raw in proc.stdout:
            at = time.perf_counter() - started
            line = raw.decode("utf-8", "replace").rstrip()
            if NINJA_STEP.match(line):
                steps_ended = at
                continue
            lines.append((at, line))
            out.write(f"{at:9.3f} {line[:400]}\n")
            if stop_at and stop_at.search(line):
                stopped = at
                sweep.kill_tree(proc)
                break
        code = proc.wait()
        seconds = stopped if stopped is not None else time.perf_counter() - started
        guard.cancel()
        out.write(f"[exit {code} after {seconds:.3f}s]\n")
    return {"seconds": seconds, "ok": stopped is not None or code == 0, "lines": lines,
            "steps_ended": steps_ended}


def configures(ran: dict) -> list[float]:
    """How long each CMake ran that `mud -v` started, from its command line to its last line."""
    out, began = [], None
    for at, line in ran["lines"]:
        if CMAKE_STARTS.search(line):
            began = at
        elif CONFIGURED in line and began is not None:
            out.append(at - began)
            began = None
    return out


def drop_caches() -> bool:
    try:
        os.sync()
        Path("/proc/sys/vm/drop_caches").write_text("3", encoding="ascii")
        return True
    except (AttributeError, OSError):
        return False


# ---------------------------------------------------------------------------------------------
# CMake's own profile


def profile(events: list[dict], top: int = 25) -> str:
    """What a --profiling-format=google-trace says: the time in the hook's own commands, less the
    searches they hand to CMake, and the commands and functions that take the most."""
    stack: list[list] = []
    own: dict[str, list] = defaultdict(lambda: [0, 0.0])
    whole: dict[str, list] = defaultdict(lambda: [0, 0.0])
    hook = searches = total = 0.0
    calls = 0
    for event in events:
        if event.get("ph") == "B":
            stack.append([event, event["ts"], 0.0])
            continue
        if event.get("ph") != "E" or not stack:
            continue
        begun, start, inner = stack.pop()
        spent = event["ts"] - start
        name = begun["name"]
        place = str((begun.get("args") or {}).get("location", ""))
        in_hook = "mud-hook" in place
        if stack:
            stack[-1][2] += spent
        else:
            total += spent
        self_time = spent - inner
        if in_hook:
            calls += 1
            if "find_" in name:
                searches += self_time
            else:
                hook += self_time
        file = place.rsplit(":", 1)[0].replace("\\", "/").rsplit("/", 1)[-1] or name
        for table, spent_there in ((own, self_time), (whole, spent)):
            row = table[f"{name} ({file})"]
            row[0] += 1
            row[1] += spent_there
    out = [f"all {total / 1e6:.2f}s; the hook's own commands {hook / 1e6:.2f}s in {calls} calls; "
           f"searches it started {searches / 1e6:.2f}s"]
    for title, table in (("itself", own), ("with what it calls", whole)):
        out.append(f"-- {title}")
        for name, (count, spent) in sorted(table.items(), key=lambda r: -r[1][1])[:top]:
            out.append(f"{spent / 1e6:9.3f}s {count:8d}  {name}")
    return "\n".join(out) + "\n"


def read_trace(path: Path) -> list[dict]:
    text = path.read_text(encoding="utf-8", errors="replace").strip()
    try:
        return json.loads(text)
    except ValueError:  # CMake was stopped before it closed the list
        return json.loads(text[:text.rindex("}")] + "}]")


def profiling_cmake(cmake: Path, folder: Path) -> Path:
    """A `cmake` that profiles each configure into `folder` (Linux)."""
    folder.mkdir(parents=True, exist_ok=True)
    script = folder / "cmake"
    script.write_text(f"""#!/bin/sh
for a in "$@"; do
  if [ "$a" = -S ]; then
    exec "{cmake}" --profiling-format=google-trace --profiling-output="{folder}/$$.json" "$@"
  fi
done
exec "{cmake}" "$@"
""", encoding="utf-8")
    script.chmod(0o755)
    return script


# ---------------------------------------------------------------------------------------------
# One project


class Build:
    """One of the ways a project is built: plain CMake, or a mud in a mode."""

    def __init__(self, label: str, folder: Path, root: str, mud: str | None = None):
        self.label, self.mud = label, mud
        self.copy, self.folder = folder, folder / root
        self.build = self.folder / ("b" if mud is None else ".mud/build/dev")
        self.times: dict[str, list[float]] = defaultdict(list)
        self.notes: dict = {}
        self.failed = ""


def measure(project: dict, spec: dict, system: str, muds: dict[str, str], work: Path,
            out: Path) -> dict:
    name = project["name"]
    project = dict(project, options={**project.get("options", {}), **spec.get("options", {})})
    root = project.get("root", ".")
    home = work / name
    home.mkdir(parents=True)
    log = out / f"{name}-{system}.log"
    say = lambda text: print(f"[{name} {system}] {text}", flush=True)
    result = {"name": name, "system": system, "builds": {}}

    say("clone and setup")
    src = home / name
    if not sweep.clone(project["repo"], project, src, project.get("submodules", True), log,
                       time.monotonic() + 1800):
        raise RuntimeError("clone failed")
    exported = home / "env"
    env = dict(os.environ, SWEEP_ENV=exported.as_posix())
    bash = shutil.which("bash") or "bash"
    for command in project.get("setup", {}).get(system, []):
        if sweep.run([bash, "-ec", command], src / root, log, 3600,
                     sweep.setup_environment(exported, env))["exit"] != 0:
            raise RuntimeError(f"setup failed: {command[:100]}")
    env = sweep.setup_environment(exported, env)
    plain_env = sweep.developer_environment(env) if system == "windows" else env

    # mud's own CMake and Ninja, for both.
    tiny = home / "t"
    tiny.mkdir()
    (tiny / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.28)\nproject(t C)\n"
                                         "add_executable(t t.c)\n", encoding="utf-8")
    (tiny / "t.c").write_text("int main(void) { return 0; }\n", encoding="utf-8")
    first = next(iter(muds.values()))
    if sweep.run([first, "build"], tiny, log, 1800, env)["exit"] != 0:
        raise RuntimeError("mud does not build a tiny project")
    tools = Path(os.environ["MUD_HOME"]) / "tools"
    exe = ".exe" if system == "windows" else ""
    cmake = next(tools.glob(f"cmake-*/**/bin/cmake{exe}"))
    ninja = next(tools.glob(f"ninja-*/**/ninja{exe}"))

    # Copies with paths of one length.
    builds = [Build("cmake", home / "p0", root)]
    for label, mud in muds.items():
        builds.append(Build(label, home / f"m{len(builds)}", root, mud))
        if system in spec.get("isolated", []):
            builds.append(Build(f"{label}, isolated", home / f"i{len(builds)}", root, mud))
    for one in builds:
        shutil.copytree(src, one.copy, symlinks=True)
        if one.mud and (project["options"] or "isolated" in one.label):
            sweep.write_manifest(one.folder, project, "isolated" in one.label)
    options = [sweep.cmake_option(k, v) for k, v in project["options"].items()]
    configure = lambda one: [str(cmake), "-G", "Ninja", "-S", str(one.folder), "-B",
                             str(one.build), "-DCMAKE_BUILD_TYPE=Debug",
                             f"-DCMAKE_MAKE_PROGRAM={ninja}", *options]

    def step(one: Build, what: str, cmd: list[str] | None = None,
             stop: re.Pattern | None = None) -> dict | None:
        if one.failed:
            return None
        cmd = cmd or ([one.mud, "build"] if one.mud else [str(ninja), "-C", str(one.build)])
        ran = timed(cmd, one.folder, log, env if one.mud else plain_env, stop)
        if not ran["ok"]:
            one.failed = f"{what} failed"
            say(f"{one.label}: {one.failed}: " + "\n".join(l for _, l in ran["lines"][-15:]))
            return None
        one.times[what].append(ran["seconds"])
        say(f"{one.label}: {what} {ran['seconds']:.2f}s")
        return ran

    def afresh(one: Build) -> None:
        folder = one.build if one.mud is None else one.folder / ".mud"
        for left in range(30, -1, -1):
            try:
                sweep.remove_tree(folder)
                return
            except OSError:  # Windows: a program that was stopped just now still holds a file
                if left == 0:
                    raise
                time.sleep(1)

    # Libraries first: what is timed is the project, with its libraries in the store, and with
    # what a package manager's toolchain file installs in its cache.
    for one in builds:
        if one.mud is None:
            sweep.run(configure(one), one.folder, log, 3600, plain_env)
        elif "isolated" in one.label:
            for package in spec.get("add", []):
                sweep.run([one.mud, "add", package], one.folder, log, 600, env)
            timed([one.mud, "-v", "build"], one.folder, log, env, NINJA_STARTS)
        else:
            timed([one.mud, "-v", "build"], one.folder, log, env, NINJA_STARTS)
        afresh(one)

    for _ in range(REPEAT):
        for one in builds:
            if one.mud is None:
                step(one, "configure", configure(one))
            else:
                ran = step(one, "configure", [one.mud, "-v", "build"], NINJA_STARTS)
                if ran:
                    one.notes.setdefault("configures", []).append(configures(ran))
            afresh(one)

    repeat = REPEAT if len(muds) == 1 else 1
    for turn in range(REPEAT):
        if turn >= repeat:
            break
        for one in builds:
            if "isolated" in one.label and turn:
                continue
            afresh(one)
            if one.mud is None:
                started = time.perf_counter()
                if sweep.run(configure(one), one.folder, log, 3600, plain_env)["exit"] or \
                        not step(one, "full build"):
                    raise RuntimeError("plain CMake does not build it")
                one.times["full build"][-1] = time.perf_counter() - started
                if one.times["full build"][-1] > LONG_BUILD_S:
                    repeat = 1
            else:
                step(one, "full build", [one.mud, "-v", "build"])
    result["full_builds"] = repeat

    # The same source file for all: one in the middle of the project's own.
    commands = json.loads((builds[0].build / "compile_commands.json").read_text(encoding="utf-8")) \
        if (builds[0].build / "compile_commands.json").exists() else []
    base = builds[0].copy.resolve()
    own = sorted({Path(c["file"]).resolve().relative_to(base).as_posix() for c in commands
                  if Path(c["file"]).resolve().is_relative_to(base)
                  and not Path(c["file"]).resolve().is_relative_to(builds[0].build.resolve())})
    if not own:
        listed = subprocess.run([str(ninja), "-C", str(builds[0].build), "-t", "inputs", "all"],
                                capture_output=True, text=True, env=plain_env).stdout.splitlines()
        own = sorted({Path(l).resolve().relative_to(base).as_posix() for l in listed
                      if l.endswith((".c", ".cc", ".cpp", ".cxx")) and Path(l).is_absolute()
                      and Path(l).resolve().is_relative_to(base)
                      and not Path(l).resolve().is_relative_to(builds[0].build.resolve())})
    source = own[len(own) // 2]
    below = Path(source).parent
    while not (base / below / "CMakeLists.txt").exists() and below != Path("."):
        below = below.parent
    lists = (below / "CMakeLists.txt").as_posix()
    result.update({"source": source, "lists": lists, "sources": len(own)})
    say(f"source {source}, lists {lists}")

    for one in builds:  # settled: a project may have steps that run in every second build
        for _ in range(2):
            step(one, "settling")
    for turn in range(REPEAT):
        # Another one first in each turn: the machine keeps what the last one read.
        order = builds[turn % len(builds):] + builds[:turn % len(builds)]
        for one in order:
            step(one, "nothing")
        for what, file in (("source", source), ("cmake", lists)):
            for one in order:
                step(one, "settling")
                time.sleep(1.1)  # past the times of what was just written, whatever keeps them
                os.utime(one.copy / file)
                step(one, what)
        for one in order:
            step(one, "settling")
            time.sleep(1.1)
            with open(one.folder / "CMakeLists.txt", "a", encoding="utf-8") as fh:
                fh.write("# one more line\n")
            step(one, "root")
        for one in order:
            step(one, "nothing")
            if one.mud:
                step(one, "status", [one.mud, "status"])
        for one in order:
            if drop_caches():
                step(one, "nothing, cold")

    for one in builds[1:]:
        if one.failed:
            continue
        hook = one.build / ".mud"
        logs = [p for p in one.build.glob("*/requests.jsonl")] or \
            [p for p in one.build.glob(".*/requests.jsonl")]
        one.notes["lookups"] = max((len({json.loads(l)["index"] for l in p.read_text(
            encoding="utf-8", errors="replace").splitlines() if l.strip()}) for p in logs), default=0)
        with open(one.folder / "CMakeLists.txt", "a", encoding="utf-8") as fh:
            fh.write("# and one more\n")
        ran = timed([one.mud, "-v", "build"], one.folder, log, env)
        one.notes["root, in turn"] = [
            (round(at, 3), line[:160]) for at, line in ran["lines"]
            if CMAKE_STARTS.search(line) or re.search(r"ninja|Build files have|Finished|Using", line)]
    if system == "linux":
        for one in builds:
            if not one.failed:
                sample(one, cmake, configure(one), home, out / f"{name}-{one.label}", env, log)

    for one in builds:
        result["builds"][one.label] = {
            "times": {k: [round(v, 3) for v in vs] for k, vs in one.times.items() if k != "settling"},
            "failed": one.failed, **one.notes}
    return result


def sample(one: Build, cmake: Path, configure: list[str], home: Path, to: Path, env: dict,
           log: Path) -> None:
    """Where the time goes: the program's own, and its configure's."""
    if one.mud and shutil.which("perf"):
        edit = f"echo '# line' >> '{one.folder}/CMakeLists.txt'"
        for what, before, command in (("nothing", "true", "build"), ("root", edit, "build"),
                                      ("status", "true", "status")):
            data = home / "perf.data"
            text = ""
            subprocess.run(["bash", "-c", f"{before}; perf record -q -F 1999 --call-graph dwarf,8192 "
                            f"-o '{data}' '{one.mud}' {command} > /dev/null 2>&1"], cwd=one.folder,
                           env=env)
            for arguments in (["--no-children", "-g", "none"], ["--children", "-g", "none"]):
                text += subprocess.run(
                    ["perf", "report", "--stdio", "-i", str(data), "--comm", "mud", "--percent-limit",
                     "0.7", *arguments], capture_output=True, text=True, env=env).stdout
            data.unlink(missing_ok=True)
            counted = subprocess.run(["strace", "-c", "-o", "/dev/stdout", one.mud, command],
                                     cwd=one.folder, env=env, capture_output=True, text=True)
            Path(f"{to}-{what}.txt").write_text(text + "\n" + counted.stdout[-4000:], encoding="utf-8")
    traces = home / f"traces-{one.copy.name}"
    script = profiling_cmake(cmake, traces)
    if one.mud:
        sweep.remove_tree(one.folder / ".mud")
        timed([one.mud, "-v", "build"], one.folder, log, dict(env, MUD_CMAKE=str(script)), NINJA_STARTS)
        time.sleep(5)
    else:
        sweep.remove_tree(one.build)
        timed([str(script), *configure[1:]], one.folder, log, env)
    for i, trace in enumerate(sorted(traces.glob("*.json"), key=lambda p: p.stat().st_mtime)):
        try:
            Path(f"{to}-configure-{i}.txt").write_text(profile(read_trace(trace)), encoding="utf-8")
        except (ValueError, KeyError) as error:
            print(f"no profile of {trace}: {error!r}", flush=True)
    sweep.remove_tree(traces)


# ---------------------------------------------------------------------------------------------
# The table


def table(results: list[dict]) -> str:
    out = ["Seconds, medians. In brackets: more than plain CMake.", ""]
    for r in sorted(results, key=lambda r: (r["name"], r["system"])):
        out += [f"### {r['name']}, {r['system']}", ""]
        if r.get("error"):
            out += [r["error"], ""]
            continue
        labels = list(r["builds"])
        out += [f"{r['sources']} sources; full builds: {r['full_builds']}; touched `{r['source']}` "
                f"and `{r['lists']}`; lookups: "
                + ", ".join(f"{l} {b['lookups']}" for l, b in r["builds"].items() if "lookups" in b),
                "", "| | " + " | ".join(labels) + " |", "|---" + "|---:" * len(labels) + "|"]
        steps = [s for s in ("configure", "full build", "nothing", "nothing, cold", "source",
                             "cmake", "root", "status")
                 if any(s in b["times"] for b in r["builds"].values())]
        for step in steps:
            plain = r["builds"]["cmake"]["times"].get(step)
            cells = []
            for label in labels:
                times = r["builds"][label]["times"].get(step)
                if not times:
                    cells.append("-")
                    continue
                here = statistics.median(times)
                more = f" ({here - statistics.median(plain):+.2f})" if plain and label != "cmake" else ""
                cells.append(f"{here:.2f}{more}")
            out.append(f"| {step} | " + " | ".join(cells) + " |")
        out += [""] + [f"{l}: {b['failed']}" for l, b in r["builds"].items() if b["failed"]] + [""]
    return "\n".join(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("names", nargs="*")
    ap.add_argument("--mud", action="append", default=[])
    ap.add_argument("--system", choices=sweep.SYSTEMS)
    ap.add_argument("--work", type=Path)
    ap.add_argument("--out", type=Path)
    ap.add_argument("--merge", nargs="+", type=Path)
    ap.add_argument("--profile", type=Path)
    args = ap.parse_args()
    if args.profile:
        print(profile(read_trace(args.profile)), end="")
        return 0
    if args.merge:
        results = [json.loads(p.read_text(encoding="utf-8"))
                   for folder in args.merge for p in sorted(folder.rglob("*.json"))]
        print(table(results))
        return 0
    muds = {label: str(Path(path).resolve()) for label, _, path in
            (item.partition("=") for item in args.mud)}
    if not (muds and args.system and args.work and args.out and args.names):
        ap.error("measuring needs --mud, --system, --work, --out and project names")
    args.out.mkdir(parents=True, exist_ok=True)
    results = []
    for name in args.names:
        spec = PROJECTS[name]
        project = next(p for p in sweep.load_projects(sweep.HERE / spec["list"]) if p["name"] == name)
        try:
            result = measure(project, spec, args.system, muds, args.work.resolve(), args.out)
        except Exception as error:  # one project must not lose the others' results
            result = {"name": name, "system": args.system, "error": repr(error)}
        (args.out / f"{name}-{args.system}.json").write_text(json.dumps(result, indent=1) + "\n",
                                                             encoding="utf-8")
        results.append(result)
        sweep.remove_tree(args.work / name)
    print(table(results))
    return 1 if any(r.get("error") for r in results) else 0


if __name__ == "__main__":
    sys.exit(main())
