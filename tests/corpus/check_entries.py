#!/usr/bin/env python3
"""Checks the index entries a pull request adds or changes (CONTRIBUTING.md).

  check_entries.py plan --base <commit> --head <commit> --out <plan.json>
      Finds the entries the change touches: registry/<name>.toml added or changed, or the
      consumer of an entry (tests/corpus/consumers/<name>.cpp or .c, or its table in
      consumers.toml). For each: that it has a consumer, and that its pin holds (the tag points
      at `rev`, the commit exists, the archive has `sha256`). Writes plan.json and prints the
      names to build, comma-separated.
  check_entries.py results <results.json>
      Exits 1 when a library of one tests/corpus/run.py run failed.
  check_entries.py report --plan <plan.json> --results <folder>
      One table of every entry: consumer, pin, and the result on each machine, from the
      run.py results.json files under the folder. Exits 1 when anything failed.

Needs git, and the network for the pins.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path
from typing import Any

import tomllib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run as corpus  # noqa: E402  (tests/corpus/run.py)

REPO_ROOT = corpus.REPO_ROOT
NAME_RE = re.compile(r"^[a-z0-9][a-z0-9_.+-]*$")
COMMIT_RE = re.compile(r"^[0-9a-f]{40}$")
MACHINES = {"linux": "Linux", "macos": "macOS", "windows": "Windows"}


def git(*args: str, cwd: Path = REPO_ROOT, check: bool = True) -> subprocess.CompletedProcess:
    env = dict(os.environ, GIT_TERMINAL_PROMPT="0")
    return subprocess.run(
        ["git", *args], cwd=cwd, env=env, capture_output=True, text=True, check=check,
        timeout=600,
    )


def consumer_tables(commit: str) -> dict[str, Any]:
    shown = git("show", f"{commit}:tests/corpus/consumers.toml", check=False)
    if shown.returncode != 0:
        return {}
    return tomllib.loads(shown.stdout).get("consumers", {})


def changed_names(base: str, head: str) -> tuple[list[str], list[str]]:
    """The entries to check, and the files of the change whose name is not an entry name."""
    diff = git("diff", "--name-status", "--no-renames", base, head, "--",
               "registry", "tests/corpus/consumers.toml", "tests/corpus/consumers").stdout
    names: set[str] = set()
    bad: list[str] = []
    for line in diff.splitlines():
        status, _, path = line.partition("\t")
        parts = path.split("/")
        if parts[0] == "registry":
            if len(parts) != 2 or not path.endswith(".toml"):
                continue
            if status.startswith("D"):
                continue
            name = parts[1][: -len(".toml")]
        elif len(parts) == 4 and parts[2] == "consumers":
            name = parts[3].rsplit(".", 1)[0]
        else:
            continue
        if NAME_RE.match(name):
            names.add(name)
        else:
            bad.append(path)
    before, after = consumer_tables(base), consumer_tables(head)
    names.update(n for n in set(before) | set(after) if before.get(n) != after.get(n))
    # Only names with an entry: a consumer of a corpus library outside the index is not one.
    names = {n for n in names if NAME_RE.match(n) and (REPO_ROOT / "registry" / f"{n}.toml").is_file()}
    return sorted(names), bad


def check_pin(entry: dict[str, Any]) -> tuple[bool, str]:
    if "git" in entry:
        url, rev, tag = str(entry["git"]), str(entry.get("rev", "")), entry.get("tag")
        if not COMMIT_RE.match(rev):
            return False, "`rev` is not a full commit"
        if tag:
            listed = git("ls-remote", "--tags", "--", url, f"refs/tags/{tag}",
                         f"refs/tags/{tag}^{{}}", check=False)
            if listed.returncode != 0:
                return False, f"cannot list the tags of {url}"
            refs = {ref: sha for sha, _, ref in (line.partition("\t") for line in listed.stdout.splitlines())}
            commit = refs.get(f"refs/tags/{tag}^{{}}", refs.get(f"refs/tags/{tag}"))
            if commit is None:
                return False, f"no tag `{tag}`"
            if commit != rev:
                return False, f"tag `{tag}` is {commit[:10]}, not {rev[:10]}"
            return True, f"tag `{tag}` is {rev[:10]}"
        with tempfile.TemporaryDirectory() as tmp:
            git("init", "--quiet", cwd=Path(tmp))
            fetched = git("fetch", "--quiet", "--depth", "1", "--", url, rev, cwd=Path(tmp), check=False)
        if fetched.returncode != 0:
            return False, f"commit {rev[:10]} cannot be fetched"
        return True, f"commit {rev[:10]} exists"
    if "url" in entry:
        url, wanted = str(entry["url"]), str(entry.get("sha256", "")).lower()
        digest = hashlib.sha256()
        try:
            with urllib.request.urlopen(url, timeout=120) as response:
                for chunk in iter(lambda: response.read(1 << 20), b""):
                    digest.update(chunk)
        except OSError as exc:
            return False, f"cannot download the archive: {exc}"
        if digest.hexdigest() != wanted:
            return False, f"the archive's SHA-256 is {digest.hexdigest()[:16]}…, not {wanted[:16]}…"
        return True, "archive SHA-256 matches"
    return False, "no `git` or `url`"


def plan(args: argparse.Namespace) -> int:
    names, bad = changed_names(args.base, args.head)
    consumers = corpus.load_consumers(corpus.DEFAULT_CONSUMERS)
    entries = []
    for name in names:
        path = REPO_ROOT / "registry" / f"{name}.toml"
        record: dict[str, Any] = {"name": name}
        try:
            entry = tomllib.loads(path.read_text(encoding="utf-8"))
        except (OSError, tomllib.TOMLDecodeError) as exc:
            entry = None
            record.update(pin_ok=False, pin=f"does not parse: {exc}")
        record["consumer"] = (
            corpus.resolve_consumer_source(name, consumers, corpus.DEFAULT_CONSUMERS_DIR) is not None
        )
        if entry is not None:
            ok, why = check_pin(entry)
            record.update(pin_ok=ok, pin=why)
        entries.append(record)
    result = {"entries": entries, "bad_files": bad}
    Path(args.out).write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(",".join(e["name"] for e in entries if e["consumer"]))
    return 0


def failed(records: list[dict[str, Any]]) -> list[str]:
    return [str(r["name"]) for r in records if r.get("result") == "fail"]


def results(args: argparse.Namespace) -> int:
    data = json.loads(Path(args.results).read_text(encoding="utf-8"))
    bad = failed(data.get("libraries", []))
    if bad:
        print(f"failed: {', '.join(bad)}", file=sys.stderr)
        return 1
    return 0


def cell(record: dict[str, Any] | None) -> tuple[str, bool]:
    if record is None:
        return "no result", False
    if record.get("result") == "pass":
        return "builds and runs", True
    if record.get("result") == "skipped":
        return f"skipped ({record.get('reason', '')})", True
    stage = record.get("failed_stage") or "?"
    line = corpus.escape_md_cell(str(record.get("error_line") or ""), 80)
    return f"fails at {stage}" + (f": {line}" if line else ""), False


def report(args: argparse.Namespace) -> int:
    planned = json.loads(Path(args.plan).read_text(encoding="utf-8"))
    by_machine: dict[str, dict[str, dict[str, Any]]] = {}
    for path in Path(args.results).glob("*/results.json"):
        machine = path.parent.name.rsplit("-", 1)[-1]
        records = json.loads(path.read_text(encoding="utf-8")).get("libraries", [])
        by_machine[machine] = {str(r["name"]): r for r in records}

    ok = not planned["bad_files"]
    lines = ["| Entry | Consumer | Pin | " + " | ".join(MACHINES.values()) + " |",
             "|---|---|---|" + "---|" * len(MACHINES)]
    for entry in planned["entries"]:
        name = entry["name"]
        row = [f"`{name}`"]
        row.append("yes" if entry["consumer"] else "**missing**: add one to tests/corpus/consumers")
        row.append(("" if entry.get("pin_ok") else "**wrong**: ") + corpus.escape_md_cell(entry.get("pin", ""), 80))
        ok = ok and entry["consumer"] and bool(entry.get("pin_ok"))
        for machine in MACHINES:
            if not entry["consumer"]:
                row.append("-")
                continue
            text, good = cell(by_machine.get(machine, {}).get(name))
            row.append(text if good else f"**{text}**")
            ok = ok and good
        lines.append("| " + " | ".join(row) + " |")
    if not planned["entries"]:
        lines.append("| (no index entry changed) |" + " |" * (2 + len(MACHINES)))
    for path in planned["bad_files"]:
        lines.append(f"\n**{path}**: not a valid entry name")
    lines.append("")
    lines.append("All checks pass." if ok else "Some checks fail: see the table.")
    print("\n".join(lines))
    return 0 if ok else 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    p = sub.add_parser("plan")
    p.add_argument("--base", required=True)
    p.add_argument("--head", required=True)
    p.add_argument("--out", required=True)
    r = sub.add_parser("results")
    r.add_argument("results")
    rep = sub.add_parser("report")
    rep.add_argument("--plan", required=True)
    rep.add_argument("--results", required=True)
    args = parser.parse_args()
    return {"plan": plan, "results": results, "report": report}[args.command](args)


if __name__ == "__main__":
    raise SystemExit(main())
