#!/usr/bin/env python3
"""Runs the end-to-end tests against a built mud binary.

    python3 tests/e2e/run.py --mud build/mud [-k pattern] [-j jobs]
"""

import argparse
import concurrent.futures
import os
import re
import subprocess
import sys
import time
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import mudtest  # noqa: E402


# Tests of commands that are not in the binary yet: run only with --deps.
GATED = ()


def without_gated_tests(suite):
    kept = unittest.TestSuite()
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            kept.addTest(without_gated_tests(item))
        elif type(item).__module__ not in GATED:
            kept.addTest(item)
    return kept


# The most tests one worker process runs: a long file is split into pieces of this size, so
# that it does not set the wall time alone.
TESTS_PER_PIECE = 4


def collect_pieces(suite):
    """The tests of `suite` as (module, label, test ids) pieces: each test class, split into
    pieces of at most TESTS_PER_PIECE tests."""
    classes = {}

    def walk(item):
        if isinstance(item, unittest.TestSuite):
            for sub in item:
                walk(sub)
        else:
            kind = type(item)
            classes.setdefault((kind.__module__, kind.__qualname__), []).append(item.id())

    walk(suite)
    pieces = []
    for (module, name), ids in classes.items():
        count = -(-len(ids) // TESTS_PER_PIECE)
        size = -(-len(ids) // count)
        for index in range(count):
            label = f"{module}.py {name}" + (f" {index + 1}/{count}" if count > 1 else "")
            pieces.append((module, label, ids[index * size : (index + 1) * size]))
    return pieces


def run_piece_subprocess(binary, ids, options):
    cmd = [sys.executable, str(Path(__file__).resolve()), "--mud", str(binary), "--jobs", "1"]
    if options.verbose:
        cmd.append("-v")
    if options.durations:
        cmd.extend(["--durations", str(options.durations)])
    cmd.extend(["--ids", *ids])

    started = time.monotonic()
    proc = subprocess.run(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    )
    return proc.returncode, proc.stdout, time.monotonic() - started


def run_parallel(binary, pieces, jobs, options):
    # Larger pieces of larger files first, to reduce the straggler tail: a file's size per test
    # is the estimate of a test's cost.
    tests_in = {}
    for module, _, ids in pieces:
        tests_in[module] = tests_in.get(module, 0) + len(ids)

    def cost(piece):
        module, label, ids = piece
        return (-(HERE / f"{module}.py").stat().st_size * len(ids) / tests_in[module], label)

    ordered = sorted(pieces, key=cost)
    if options.shard:
        # Every Nth piece of the cost order, so that the shards are about as heavy as each other.
        index, count = options.shard
        ordered = ordered[index - 1 :: count]
    total_pieces = len(ordered)
    total_tests = sum(len(ids) for _, _, ids in ordered)
    total_files = len(tests_in)
    workers = min(jobs, total_pieces)

    started = time.monotonic()
    failures = []
    completed = 0

    with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
        future_map = {
            pool.submit(run_piece_subprocess, binary, ids, options): (label, len(ids))
            for _, label, ids in ordered
        }
        for future in concurrent.futures.as_completed(future_map):
            label, count = future_map[future]
            rc, output, elapsed = future.result()
            completed += 1
            status = "PASS" if rc == 0 else "FAIL"
            skipped = re.search(r"skipped=(\d+)", output.rsplit("\n\n", 1)[-1])
            note = f", {skipped[1]} skipped" if skipped else ""
            print(
                f"[{completed:>{len(str(total_pieces))}}/{total_pieces}] "
                f"{status} {label} ({count} tests{note}, {elapsed:.1f}s)",
                file=sys.stderr,
                flush=True,
            )
            if rc != 0:
                failures.append((label, rc, output))
            elif (options.verbose or options.durations) and output:
                sys.stderr.write(output)
                sys.stderr.flush()

    total_elapsed = time.monotonic() - started
    if failures:
        failures.sort(key=lambda item: item[0])
        for label, rc, output in failures:
            print("=" * 70, file=sys.stderr)
            print(f"FAILED: {label} (exit {rc})", file=sys.stderr)
            print("=" * 70, file=sys.stderr)
            if output:
                sys.stderr.write(output)
                if not output.endswith("\n"):
                    sys.stderr.write("\n")
        failed_list = ", ".join(label for label, _, _ in failures)
        print(
            f"Ran {total_tests} tests across {total_files} files in {total_elapsed:.2f}s "
            f"(FAILED: {failed_list})",
            file=sys.stderr,
        )
        return 1

    print(
        f"Ran {total_tests} tests across {total_files} files in {total_elapsed:.2f}s (OK)",
        file=sys.stderr,
    )
    return 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mud", required=True, help="path to the mud binary under test")
    parser.add_argument("-k", dest="pattern", default=None, help="only run tests matching this")
    parser.add_argument(
        "--file",
        dest="file_pattern",
        default=None,
        help="only run tests from this file (e.g. test_cli.py)",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=1,
        help="parallel worker processes across test files (0 uses CPU count; default: 1)",
    )
    parser.add_argument("-v", dest="verbose", action="store_true")
    # Used by the parallel runner: the worker process runs just these tests.
    parser.add_argument("--ids", nargs="+", default=None, help=argparse.SUPPRESS)
    parser.add_argument(
        "--deps",
        action="store_true",
        help="also run the tests of `mud add`, `remove` and `update` (test_deps_cli)",
    )
    parser.add_argument(
        "--durations",
        type=int,
        default=0,
        metavar="N",
        help="print the N slowest tests of each file",
    )
    parser.add_argument(
        "--shard",
        default=None,
        metavar="I/N",
        help="run only the I-th of N equal parts of the tests (1-based), for splitting a run "
        "across machines",
    )
    options = parser.parse_args()

    if options.shard:
        try:
            index, count = (int(part) for part in options.shard.split("/"))
        except ValueError:
            index = count = 0
        if not 1 <= index <= count:
            print("error: --shard takes I/N with 1 <= I <= N", file=sys.stderr)
            return 2
        options.shard = (index, count)

    if options.jobs < 0:
        print("error: --jobs must be 0 or greater", file=sys.stderr)
        return 2
    jobs = (os.cpu_count() or 1) if options.jobs == 0 else options.jobs

    binary = Path(options.mud).resolve()
    if not binary.is_file():
        print(f"error: no such binary: {binary}", file=sys.stderr)
        return 2
    mudtest.MUD_BINARY = binary

    loader = unittest.TestLoader()
    if options.ids:
        suite = loader.loadTestsFromNames(options.ids)
        return run_serial(suite, options)
    if options.pattern:
        loader.testNamePatterns = [f"*{options.pattern}*"]
    discover_pattern = options.file_pattern or "test_*.py"
    suite = loader.discover(str(HERE), pattern=discover_pattern)
    if not (options.deps or os.environ.get("MUD_TEST_DEPS") == "1"):
        # `mud add`, `remove` and `update` are not in the commands yet; these tests cannot pass.
        suite = without_gated_tests(suite)
    if not suite.countTestCases():
        # Else a workflow that names a file which is gone would pass.
        print("error: no test matches", file=sys.stderr)
        return 2

    if jobs > 1 or options.shard:
        pieces = collect_pieces(suite)
        if len(pieces) > 1 and all((HERE / f"{module}.py").is_file() for module, _, _ in pieces):
            return run_parallel(binary, pieces, jobs, options)
    return run_serial(suite, options)


def run_serial(suite, options):
    runner = unittest.TextTestRunner(verbosity=2 if options.verbose else 1)
    if options.durations:
        runner.resultclass = TimedResult
    result = runner.run(suite)
    if options.durations:
        slowest = sorted(result.timings, key=lambda pair: -pair[1])[: options.durations]
        print("Slowest tests:", file=sys.stderr)
        for test_id, seconds in slowest:
            print(f"  {seconds:7.2f}s {test_id}", file=sys.stderr)
    return 0 if result.wasSuccessful() else 1


class TimedResult(unittest.TextTestResult):
    """Records how long each test took, setUp and tearDown included."""

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        self.timings = []

    def startTest(self, test):
        self._started = time.monotonic()
        super().startTest(test)

    def stopTest(self, test):
        super().stopTest(test)
        self.timings.append((test.id(), time.monotonic() - self._started))


if __name__ == "__main__":
    sys.exit(main())
