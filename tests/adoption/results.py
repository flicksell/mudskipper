"""The rows of the Adoption workflow: what one project did on one system, the table of a run, and
whether `mud` did worse than plain CMake.

    python3 tests/adoption/results.py --merge <folder of rows> --systems Linux Windows

Prints the table, adds it to $GITHUB_STEP_SUMMARY when set, and exits 1 when plain CMake builds a
project that `mud build` does not, or when moving a library fails and `mud` does not say how to
go back. Nothing else is `mud`'s fault: a project that plain CMake does not build on a machine
measures nothing there, and its row says so. A system on which no project was measured is no answer,
and exits 1 as well."""

import argparse
import json
import os
import sys
from pathlib import Path

BUILDS, FAILS = "builds", "fails"
STOPS = "stops with the way back"  # an error that names `mud remove`, after which it builds again
NOT_MEASURED = "not measured"


def new_row(project, system):
    """`plain` and `mud` are BUILDS, FAILS or NOT_MEASURED; `moves` has (library, BUILDS, STOPS or
    FAILS); `notes` says why, for whoever reads the table."""
    return {"project": project, "system": system, "plain": NOT_MEASURED, "mud": NOT_MEASURED,
            "moves": [], "notes": [], "times": ""}


def worse(row):
    """What `mud` does worse than plain CMake in this row, in words; empty when nothing."""
    where = f"{row['project']} on {row['system']}"
    found = []
    if row["plain"] == BUILDS and row["mud"] == FAILS:
        found.append(f"{where}: plain CMake builds it and `mud build` does not")
    found += [f"{where}: moving `{library}` fails, and mud does not say how to go back"
              for library, result in row["moves"] if result == FAILS]
    return found


def unmeasured(rows, systems):
    """The systems on which plain CMake built no project, so that nothing was compared."""
    return [f"nothing was measured on {system}" for system in systems
            if not any(row["system"] == system and row["plain"] == BUILDS for row in rows)]


def _cell(text):
    return " ".join(str(text).split()).replace("|", "\\|")


def table(rows):
    lines = ["| Project | System | Plain CMake | `mud build` | Moved to mud | Notes | Times |",
             "|---|---|---|---|---|---|---|"]
    for row in rows:
        moves = "; ".join(f"`{library}`: {result}" for library, result in row["moves"]) or "-"
        cells = [row["project"], row["system"], row["plain"], row["mud"], moves,
                 "; ".join(row["notes"]), row["times"]]
        if worse(row):
            cells = [f"**{_cell(cell)}**" if cell else "" for cell in cells]
        lines.append("| " + " | ".join(map(_cell, cells)) + " |")
    return "\n".join(lines) + "\n"


def say(text):
    print(text, flush=True)
    if path := os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(path, "a", encoding="utf-8") as out:
            out.write(text + "\n")


def save(row, out):
    """The row of one job: in its own summary, and in a file of `out` for the job that merges."""
    say(table([row]))
    if out:
        out = Path(out)
        out.mkdir(parents=True, exist_ok=True)
        (out / f"{row['system']}-{row['project']}.json").write_text(json.dumps(row),
                                                                     encoding="utf-8")


def merged(folder, expected):
    """The rows in `folder` of the (project, system) pairs in `expected`, in that order. A job
    that left none (it had no runner, or broke off) has a row that says so."""
    found = {}
    for path in sorted(Path(folder).rglob("*.json")):
        row = json.loads(path.read_text(encoding="utf-8"))
        found[row["project"], row["system"]] = row
    rows = []
    for pair in expected:
        row = found.get(pair)
        if row is None:
            row = new_row(*pair)
            row["notes"].append("no result: the job had no runner or broke off")
        rows.append(row)
    return rows


def main():
    import projects
    parser = argparse.ArgumentParser()
    parser.add_argument("--merge", required=True)
    parser.add_argument("--systems", required=True, nargs="+", choices=sorted(projects.SYSTEMS))
    args = parser.parse_args()
    rows = merged(args.merge, [(name, system) for system in args.systems
                               for name in projects.tried_on(system)])
    measured = [row for row in rows if row["plain"] == BUILDS]
    faults = [fault for row in rows for fault in worse(row)] + unmeasured(rows, args.systems)
    built = sum(row["mud"] == BUILDS for row in measured)
    say(f"Plain CMake builds {len(measured)} of {len(rows)}; of those `mud build` builds {built}."
        "\n\n" + table(rows))
    if faults:
        say("\n".join(f"- {fault}" for fault in faults))
        sys.exit(1)


if __name__ == "__main__":
    main()
