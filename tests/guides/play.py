#!/usr/bin/env python3
"""Plays the pages of the documents as a reader does, and says where they are not true.

    python3 tests/guides/play.py --mud build/mud --out transcripts [--offline] [<page>...]
    python3 tests/guides/play.py --list

A page is its path in the repository: README.md, docs/getting-started.md, examples/word-count/README.md;
or a folder, for all in it. Without one, all of them are played. --offline takes only those that need no network. Each is
played in a new folder with a new home folder (guide.py), and what pages.py says it takes as given.
--small leaves out what builds a large library.
Exits 1 when something is not as the page says. Python 3.11 or newer, standard library only."""

import argparse
import os
import sys
import tempfile
import time
import traceback
from pathlib import Path

import pages
from guide import REPO, SYSTEM, Guide, remove


def play(name, given):
    function, _ = pages.PAGES[name]
    with tempfile.TemporaryDirectory(prefix="g", dir=given.scratch, ignore_cleanup_errors=True) as scratch:
        root = Path(scratch).resolve()
        guide = Guide(name, given.mud, root / "g", given.offline, given.small)
        started = time.monotonic()
        with guide.serving():
            try:
                if name not in pages.FIRST:
                    guide.ready()
                function(guide)
            except Exception:  # what comes after it on the page is not played: that is one problem
                guide.problem("(the rest of the page)", traceback.format_exc())
        guide.seconds = round(time.monotonic() - started)
        remove(root)
    (given.out / (name.replace("/", "-").removesuffix(".md") + ".txt")).write_text(
        "\n".join(guide.log) + "\n", encoding="utf-8")
    return guide


def report(guides):
    text = [f"# The pages on {SYSTEM}", "", "| Page | Blocks | Played | Problems | Seconds |", "|---|---|---|---|---|"]
    for guide in guides:
        played = sum(fate == "played" for fate in guide.fate.values())
        text.append(f"| {guide.page} | {len(guide.blocks)} | {played} | {len(guide.problems)} | {guide.seconds} |")
    for guide in guides:
        left = [f"- line {line}: {why}" for line, why in guide.fate.items() if why != "played"]
        if left:
            text += ["", f"Not played in {guide.page}:", *left]
    for guide in guides:
        for heading, line, says, happened in guide.problems:
            text += ["", f"## {guide.page}:{line}, {heading}", "", "The page:", "", "````", says, "````", "",
                     "What happened:", "", "````", happened, "````"]
    return "\n".join(text) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--mud", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--scratch", help="where the folders are made: a short path on Windows")
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--small", action="store_true", help="leave out what builds a large library")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("pages", nargs="*")
    given = parser.parse_args()
    def chosen(name):
        return not (given.offline and pages.PAGES[name][1]) and not (given.small and name in pages.LARGE)

    names = []
    for asked in given.pages or [""]:
        found = [name for name in pages.PAGES if name == asked or name.startswith(asked.rstrip("/") + "/" if asked else "")]
        if not found:
            parser.error(f"no such page: {asked}")
        names += [name for name in found if name == asked or chosen(name)]
    if given.list:
        print("\n".join(names))
        return 0
    if not given.mud or not given.out:
        parser.error("--mud and --out are needed")
    given.mud = given.mud.resolve()
    given.out.mkdir(parents=True, exist_ok=True)
    guides = []
    for name in names:
        guides.append(play(name, given))
        print(f"{name}: {len(guides[-1].problems)} problems, {guides[-1].seconds} s", flush=True)
        # After each page, so that a run cut short leaves what it found.
        (given.out / "report.md").write_text(report(guides), encoding="utf-8")
    text = report(guides)
    print(text)
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as summary:
            summary.write(text)
    return 1 if any(guide.problems for guide in guides) else 0


if __name__ == "__main__":
    sys.exit(main())
