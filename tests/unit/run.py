#!/usr/bin/env python3
"""Runs the unit tests in several processes at once.

    python3 tests/unit/run.py build/mud_unit [--jobs N] [--slowest N]

Each process runs a few test cases that follow each other; the parts together are all of them,
which is checked. The output of a part that fails is shown whole."""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import time

PART = 12  # test cases


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("program")
    parser.add_argument("--jobs", type=int, default=0, help="0: one for each processor")
    parser.add_argument("--slowest", type=int, default=40, help="how many of the slowest to list")
    given = parser.parse_args()
    program = os.path.abspath(given.program)

    counted = subprocess.run([program, "--count", "--no-colors=true"], capture_output=True, text=True, errors="replace")
    total = int(re.search(r"filters: (\d+)", counted.stdout)[1])

    def run(first):
        args = [program, f"--first={first}", f"--last={min(first + PART - 1, total)}", "--duration=true", "--no-colors=true"]
        done = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
        return done.returncode, done.stdout

    started = time.monotonic()
    failed, durations = 0, []
    with concurrent.futures.ThreadPoolExecutor(given.jobs or os.cpu_count() or 1) as pool:
        for code, output in pool.map(run, range(1, total + 1, PART)):
            # One line for each test case that ran: doctest's own summary counts the others too.
            durations += [(float(s), name) for s, name in re.findall(r"^([0-9.]+) s: (.*)$", output, re.M)]
            if code != 0:
                failed += 1
                print("\n".join(line for line in output.splitlines() if not re.match(r"[0-9.]+ s: ", line)))
                print(f"exit code {code}")
    ran = len(durations)
    print(f"{ran} of {total} unit tests ran in {time.monotonic() - started:.0f} s; slowest:")
    for seconds, name in sorted(durations, reverse=True)[: given.slowest]:
        print(f"{seconds:8.2f} s  {name}")
    if failed or ran != total:
        sys.exit(f"{failed} parts failed" if failed else "not every test ran")


if __name__ == "__main__":
    main()
