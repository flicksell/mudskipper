#!/usr/bin/env python3
"""Runs the end-to-end tests against a built cx binary.

    python3 tests/e2e/run.py --cx build/cx [-k pattern]
"""

import argparse
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import cxtest  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, help="path to the cx binary under test")
    parser.add_argument("-k", dest="pattern", default=None, help="only run tests matching this")
    parser.add_argument("-v", dest="verbose", action="store_true")
    options = parser.parse_args()

    binary = Path(options.cx).resolve()
    if not binary.is_file():
        print(f"error: no such binary: {binary}", file=sys.stderr)
        return 2
    cxtest.CX_BINARY = binary

    loader = unittest.TestLoader()
    if options.pattern:
        loader.testNamePatterns = [f"*{options.pattern}*"]
    suite = loader.discover(str(HERE), pattern="test_*.py")
    result = unittest.TextTestRunner(verbosity=2 if options.verbose else 1).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    sys.exit(main())
