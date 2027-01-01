#!/usr/bin/env python3
"""A day of ordinary work on small projects of the kinds people start, played with `mud`.

    python3 tests/journeys/play.py --mud build/mud --out transcripts [<journey>...]

Each folder here is one journey: `day.py` has what the person does, and the files beside it are what
the person writes. The journeys share one per-user folder, empty at the start, as one person's do.
Each command is held to what the documents promise; a command that ends or answers otherwise is a
problem, and with one the run fails. The transcripts are for reading: they show what no check asks.

On Linux some of the journeys install packages with `sudo apt-get`, as the documents say, and on macOS
one does with Homebrew. Python 3.9
or newer, standard library only."""

import argparse
import importlib.util
import json
import os
import shutil
import sys
import tempfile
import traceback
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from person import SYSTEM, Person  # noqa: E402

ALL = ["tool", "server", "client", "game", "panel", "library", "database", "numbers", "text", "pair", "plugin",
       "existing", "overlay", "borrowed", "sdk", "publish", "deliver", "systems",
       "leaving", "comet", "tally", "measure", "toolbox", "studio"]


def day(journey):
    spec = importlib.util.spec_from_file_location(f"{journey}_day", HERE / journey / "day.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--mud", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("journeys", nargs="*", metavar="journey", help=", ".join(ALL))
    options = parser.parse_args()
    for journey in options.journeys:
        if journey not in ALL:
            parser.error(f"no journey `{journey}`: {', '.join(ALL)}")
    options.out.mkdir(parents=True, exist_ok=True)

    folder = Path(tempfile.mkdtemp(prefix="day-")).resolve()
    programs = folder / "programs"  # `mud` alone, so that nothing beside it is found
    programs.mkdir()
    shutil.copy2(options.mud, programs / ("mud.exe" if os.name == "nt" else "mud"))
    people = []
    for journey in options.journeys or ALL:
        person = Person(journey, programs / "mud", folder, options.out)
        people.append(person)
        print(f"{journey}...", flush=True)
        try:
            day(journey).play(person)
        except Exception:
            person.problem(person.commands[-1][0] if person.commands else "", "the day broke off\n" + traceback.format_exc())
        for line, text in person.problems:
            print(f"  `{line}`: {text}", flush=True)
    result(people, options.out)
    return 1 if any(person.problems for person in people) else 0


def result(people, out):
    lines = [f"### {SYSTEM}", "", "| Journey | Commands | of `mud` | Minutes | Not as expected |", "|---|---|---|---|---|"]
    for person in people:
        mud = [line for line, _, _ in person.commands if "mud " in line]
        minutes = sum(seconds for _, _, seconds in person.commands) / 60
        lines.append(f"| {person.journey} | {len(person.commands)} | {len(mud)} | {minutes:.1f} | {len(person.problems)} |")
    lines += [""] + [f"- {person.journey}: `{line}`: {text.splitlines()[0]}" for person in people
                     for line, text in person.problems]
    text = "\n".join(lines) + "\n"
    print(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
            summary.write(text)
    (out / "commands.json").write_text(json.dumps(
        {person.journey: {"commands": person.commands, "problems": person.problems} for person in people}, indent=1),
        encoding="utf-8")


if __name__ == "__main__":
    sys.exit(main())
