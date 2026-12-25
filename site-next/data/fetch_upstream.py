#!/usr/bin/env python3
"""Writes data/upstream.json: what GitHub says about each library's repository.

  python3 data/fetch_upstream.py

One line for each library that has a GitHub address, in `git`, `url` or `repositories`: the
repository's description, homepage, topics and the licence GitHub recognises in it. Needs `gh`,
signed in. The file is committed, so a build of the site asks nobody anything.

GitHub reads the licence of the default branch, not of the version in the registry. A notes file
says it better and wins over this one.
"""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import subprocess
import tomllib
from typing import Any

HERE = Path(__file__).resolve().parent
REGISTRY = HERE.parent.parent / "registry"
FIELDS = "nameWithOwner description homepageUrl isArchived licenseInfo { spdxId name } repositoryTopics(first: 12) { nodes { topic { name } } }"
BATCH = 40


def github_repository(entry: dict[str, Any]) -> tuple[str, str] | None:
    for url in [entry.get("git", ""), entry.get("url", ""), *entry.get("repositories", [])]:
        found = re.match(r"https://github\.com/([^/]+)/([^/]+?)(?:\.git)?(?:/|$)", url)
        if found:
            return found.group(1), found.group(2)
    return None


def ask(batch: list[tuple[str, tuple[str, str]]]) -> dict[str, Any]:
    parts = [
        f"r{i}: repository(owner: {json.dumps(owner)}, name: {json.dumps(repo)}) {{ {FIELDS} }}"
        for i, (_, (owner, repo)) in enumerate(batch)
    ]
    # `gh` exits 1 when one repository of many is gone, and still prints the rest.
    done = subprocess.run(["gh", "api", "graphql", "-f", f"query={{ {' '.join(parts)} }}"], capture_output=True, text=True)
    data = json.loads(done.stdout or "{}").get("data")
    if data is None:
        raise SystemExit(f"error: GitHub did not answer: {done.stderr.strip()}")
    return {name: data[f"r{i}"] for i, (name, _) in enumerate(batch) if data.get(f"r{i}")}


def main() -> int:
    wanted = []
    for path in sorted(REGISTRY.glob("*.toml")):
        entry = tomllib.loads(path.read_text(encoding="utf-8"))
        repository = github_repository(entry)
        if repository:
            wanted.append((entry["name"], repository))
    answers: dict[str, Any] = {}
    with ThreadPoolExecutor(4) as pool:
        for part in pool.map(ask, [wanted[i:i + BATCH] for i in range(0, len(wanted), BATCH)]):
            answers.update(part)

    rows = []
    for name, answer in sorted(answers.items()):
        licence = answer["licenseInfo"] or {}
        row = {
            "repository": answer["nameWithOwner"],
            "description": (answer["description"] or "").strip(),
            "homepage": (answer["homepageUrl"] or "").strip(),
            "licence": "" if licence.get("spdxId") in (None, "NOASSERTION") else licence["spdxId"],
            "topics": sorted(node["topic"]["name"] for node in answer["repositoryTopics"]["nodes"]),
            "archived": answer["isArchived"],
        }
        rows.append(f"    {json.dumps(name)}: {json.dumps({k: v for k, v in row.items() if v}, ensure_ascii=False)}")
    date = datetime.now(timezone.utc).strftime("%Y-%m-%d")
    text = f'{{\n  "date": "{date}",\n  "libraries": {{\n' + ",\n".join(rows) + "\n  }\n}\n"
    (HERE / "upstream.json").write_text(text, encoding="utf-8")
    print(f"{len(rows)} of {len(wanted)} repositories answered")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
