#!/usr/bin/env python3
"""Runs the end-to-end tests against a built mud binary.

    python3 tests/e2e/run.py --mud build/mud [-k pattern]
"""

import argparse
import os
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import mudtest  # noqa: E402


# Tests of commands that are not in the binary yet: run only with --deps.
GATED = ("test_deps_cli",)


def without_gated_tests(suite):
    kept = unittest.TestSuite()
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            kept.addTest(without_gated_tests(item))
        elif type(item).__module__ not in GATED:
            kept.addTest(item)
    return kept


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mud", required=True, help="path to the mud binary under test")
    parser.add_argument("-k", dest="pattern", default=None, help="only run tests matching this")
    parser.add_argument("-v", dest="verbose", action="store_true")
    parser.add_argument(
        "--deps",
        action="store_true",
        help="also run the tests of `mud add`, `remove` and `update` (test_deps_cli)",
    )
    options = parser.parse_args()

    binary = Path(options.mud).resolve()
    if not binary.is_file():
        print(f"error: no such binary: {binary}", file=sys.stderr)
        return 2
    mudtest.MUD_BINARY = binary

    loader = unittest.TestLoader()
    if options.pattern:
        loader.testNamePatterns = [f"*{options.pattern}*"]
    suite = loader.discover(str(HERE), pattern="test_*.py")
    if not (options.deps or os.environ.get("MUD_TEST_DEPS") == "1"):
        # `mud add`, `remove` and `update` are not in the commands yet; these tests cannot pass.
        suite = without_gated_tests(suite)
    result = unittest.TextTestRunner(verbosity=2 if options.verbose else 1).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
