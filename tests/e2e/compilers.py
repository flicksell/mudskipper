#!/usr/bin/env python3
"""Runs the compiler subset (test_compilers.py) for one compiler and writes what happened as
JSON, and turns a folder of such files into the table of docs/notes/compilers.md.

    python3 tests/e2e/compilers.py run --mud build/mud --system "Ubuntu 24.04" \\
        --label "GCC 14" --out results/gcc-14 [--jobs 4]
    python3 tests/e2e/compilers.py table results/ docs/notes/compilers.md

`run` uses CC, CXX and the MUD_TEST_* variables test_compilers.py describes, and exits 1 when a
test failed. `table` reads every result.json under the folder and replaces the part of the page
between the two result markers.
"""

import argparse
import concurrent.futures
import datetime
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

BEGIN = "<!-- results:begin -->"
END = "<!-- results:end -->"


def test_ids():
    suite = unittest.TestLoader().discover(str(HERE), pattern="test_compilers.py")
    ids = []

    def walk(item):
        if isinstance(item, unittest.TestSuite):
            for sub in item:
                walk(sub)
        else:
            ids.append(item.id())

    walk(suite)
    return ids


def run_one(mud, test_id, env):
    proc = subprocess.run(
        [sys.executable, str(HERE / "run.py"), "--mud", str(mud), "--jobs", "1", "--ids", test_id],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
        env=env,
    )
    if proc.returncode != 0:
        status = "fail"
    elif "skipped=" in proc.stdout:
        status = "skip"
    else:
        status = "pass"
    return test_id.rsplit(".", 1)[-1], status, proc.stdout


def run(options):
    out = Path(options.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    skipped = os.environ.get("MUD_SKIP", "")
    if skipped:
        # The machine does not have this compiler (compiler_setup.sh said why).
        result = {"system": options.system, "label": options.label, "tests": {}, "notes": skipped,
                  "date": datetime.date.today().isoformat(), "run": os.environ.get("GITHUB_RUN_ID", "")}
        (out / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(f"not run: {skipped}", file=sys.stderr)
        return 0
    report = Path(tempfile.mkdtemp(prefix="mud-compiler-report-"))
    env = dict(os.environ, MUD_COMPILER_REPORT=str(report))
    tests = {}
    failures = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=options.jobs) as pool:
        futures = [pool.submit(run_one, options.mud, test_id, env) for test_id in test_ids()]
        for future in concurrent.futures.as_completed(futures):
            name, status, output = future.result()
            tests[name] = status
            print(f"{status.upper():4} {name}", file=sys.stderr, flush=True)
            if status == "fail":
                failures.append((name, output))
    for name, output in sorted(failures):
        print("=" * 70 + f"\nFAILED: {name}\n" + "=" * 70 + f"\n{output}", file=sys.stderr)

    def read(name):
        path = report / name
        return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else None

    result = {
        "system": options.system,
        "label": options.label,
        "cc": os.environ.get("CC", ""),
        "cxx": os.environ.get("CXX", ""),
        "tests": dict(sorted(tests.items())),
        "identity": read("identity.json"),
        "standards": read("standards.json"),
        "date": datetime.date.today().isoformat(),
        "run": os.environ.get("GITHUB_RUN_ID", ""),
        "notes": options.notes or "",
    }
    (out / "result.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return 1 if failures else 0


def cell(result):
    tests = result.get("tests") or {}
    failed = sorted(name for name, status in tests.items() if status == "fail")
    if not tests:
        return "not on the runner"
    if failed:
        return "fails: " + ", ".join(name.removeprefix("test_") for name in failed)
    skipped = sorted(name for name, status in tests.items() if status == "skip")
    return "works" + (" (skipped: " + ", ".join(n.removeprefix("test_") for n in skipped) + ")" if skipped else "")


def detected(result):
    mud = (result.get("identity") or {}).get("mud")
    if not mud:
        return "not detected"
    return f"{mud['id']} {mud['version']}, {mud['stdlib']}" + (", cl-style" if mud["frontend"] == "msvc" else "")


def standards(result):
    found = result.get("standards") or {}
    newest = [cpp for cpp in ("26", "23") if found.get(cpp)]
    if newest:
        return f"C++{newest[0]}"
    return "C++20" if found else "?"


def table(options):
    results = []
    for path in sorted(Path(options.results).rglob("result.json")):
        results.append(json.loads(path.read_text(encoding="utf-8")))
    order = {"Linux": 0, "Ubuntu": 0, "Alpine": 0, "Arch": 0, "macOS": 1, "Windows": 2}

    def key(result):
        system = result["system"]
        return (min((rank for word, rank in order.items() if system.startswith(word)), default=3), system, result["label"])

    results.sort(key=key)
    runs = sorted({r["run"] for r in results if r.get("run")})
    dates = sorted({r["date"] for r in results if r.get("date")})
    lines = [
        BEGIN,
        "",
        f"From the Compilers workflow, run{'s' if len(runs) > 1 else ''} {', '.join(runs) or '(local)'}"
        f" ({', '.join(dates)}). Regenerate with `tests/e2e/compilers.py table`.",
        "",
        "| System | Compiler | Detected by mud | Newest standard | Result | Notes |",
        "|---|---|---|---|---|---|",
    ]
    for result in results:
        lines.append(
            f"| {result['system']} | {result['label']} | {detected(result)} | {standards(result)} | "
            f"{cell(result)} | {result.get('notes', '')} |"
        )
    lines += ["", END]
    page = Path(options.page)
    text = page.read_text(encoding="utf-8")
    begin, end = text.find(BEGIN), text.find(END)
    if begin < 0 or end < 0:
        print(f"error: {page} has no {BEGIN} … {END} markers", file=sys.stderr)
        return 2
    page.write_text(text[:begin] + "\n".join(lines) + text[end + len(END):], encoding="utf-8")
    return 0


def main():
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest="command", required=True)
    run_parser = commands.add_parser("run")
    run_parser.add_argument("--mud", required=True)
    run_parser.add_argument("--system", required=True)
    run_parser.add_argument("--label", required=True)
    run_parser.add_argument("--out", required=True)
    run_parser.add_argument("--notes", default="")
    run_parser.add_argument("--jobs", type=int, default=4)
    table_parser = commands.add_parser("table")
    table_parser.add_argument("results")
    table_parser.add_argument("page")
    options = parser.parse_args()
    if options.command == "run":
        options.mud = Path(options.mud).resolve()
        return run(options)
    return table(options)


if __name__ == "__main__":
    sys.exit(main())
