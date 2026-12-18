#!/usr/bin/env python3
"""Compare two mudskipper corpus results.json files (e.g. minimal vs loaded).

Reports libraries that worked in one run and not the other, and every
difference in recorded system_paths and non-platform linked shared libraries.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run import is_platform_library  # noqa: E402


class CompareError(Exception):
    """Input or format error while loading results."""


def load_results_file(path: Path) -> dict[str, Any]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except OSError as exc:
        raise CompareError(f"cannot read {path}: {exc}") from exc
    except json.JSONDecodeError as exc:
        raise CompareError(f"invalid JSON in {path}: {exc}") from exc

    if not isinstance(data, dict) or not isinstance(data.get("libraries"), list):
        raise CompareError(f"{path} does not contain a top-level 'libraries' list")
    return data


def load_results(path: Path) -> dict[str, Any]:
    if not path.is_dir():
        return load_results_file(path)

    files = sorted(path.rglob("results.json"))
    if not files:
        raise CompareError(f"no results.json files found under {path}")

    libraries: list[dict[str, Any]] = []
    seen_names: set[str] = set()
    mode: str | None = None

    for file_path in files:
        data = load_results_file(file_path)
        file_mode = data.get("mode")
        if isinstance(file_mode, str):
            if mode is None:
                mode = file_mode
            elif mode != file_mode:
                raise CompareError(
                    f"conflicting modes under {path}: {mode!r} vs {file_mode!r}"
                )
        for item in data["libraries"]:
            if not isinstance(item, dict) or not isinstance(item.get("name"), str):
                raise CompareError(f"invalid library record in {file_path}")
            name = item["name"]
            if name in seen_names:
                raise CompareError(f"duplicate library {name!r} under {path}")
            seen_names.add(name)
            libraries.append(item)

    libraries.sort(key=lambda rec: (int(rec.get("rank", 0)), str(rec.get("name", ""))))
    merged: dict[str, Any] = {
        "total": len(libraries),
        "worked": sum(1 for rec in libraries if record_works(rec)),
        "libraries": libraries,
    }
    if mode is not None:
        merged["mode"] = mode
    return merged


def index_by_name(data: dict[str, Any]) -> dict[str, dict[str, Any]]:
    by_name: dict[str, dict[str, Any]] = {}
    for item in data["libraries"]:
        if isinstance(item, dict) and isinstance(item.get("name"), str):
            by_name[item["name"]] = item
    return by_name


def record_works(record: dict[str, Any]) -> bool:
    if "works" in record:
        return bool(record["works"])
    return record.get("result") == "pass"


def format_outcome(record: dict[str, Any]) -> str:
    result = str(record.get("result", "pass" if record_works(record) else "fail"))
    if result == "fail":
        stage = record.get("failed_stage")
        return f"fail ({stage})" if stage else "fail"
    if result == "skipped":
        reason = record.get("reason")
        return f"skipped ({reason})" if reason else "skipped"
    return result


def system_path_of(item: Any) -> str:
    """The path of one recorded system path: `ENTRY=/path`, a dict, or a bare path."""
    if isinstance(item, dict):
        return str(item.get("path", ""))
    text = str(item)
    if "=" in text and not text.startswith("/"):
        return text.split("=", 1)[1]
    return text


def extract_system_paths(record: dict[str, Any]) -> set[str]:
    paths = {system_path_of(p) for p in (record.get("system_paths") or []) if p}
    for entry in record.get("entries") or []:
        if isinstance(entry, dict):
            for p in entry.get("system_paths") or []:
                if p:
                    paths.add(system_path_of(p))
    paths.discard("")
    return paths


def extract_shared_libs(record: dict[str, Any]) -> set[str]:
    libs = record.get("linked_libs")
    if libs is None:
        libs = record.get("non_platform_shared_libs")
    return {str(lib) for lib in (libs or []) if lib}


def extract_non_platform_libs(record: dict[str, Any]) -> set[str]:
    return {str(lib) for lib in (record.get("non_platform_shared_libs") or []) if lib}


def platform_libraries(*datas: dict[str, Any]) -> set[str]:
    names: set[str] = set()
    for data in datas:
        for rec in data["libraries"]:
            if isinstance(rec, dict):
                names.update(str(n) for n in (rec.get("platform_libraries") or []))
    return names


def is_library_path(path: str) -> bool:
    base = os.path.basename(path)
    return ".so." in base or base.endswith((".so", ".a"))


def expected_difference(path: str, platform_names: set[str]) -> bool:
    """A difference that two machines may have: a library of the platform's packages."""
    return is_library_path(path) and is_platform_library(path, platform_names)


def escape_cell(text: str, max_len: int = 160) -> str:
    compact = " ".join(text.split())
    if len(compact) > max_len:
        compact = compact[: max_len - 3] + "..."
    return compact.replace("|", "\\|")


def format_code_list(items: list[str]) -> str:
    if not items:
        return "-"
    return ", ".join(f"`{item.replace('|', '\\|')}`" for item in items)


def rank_of(left: dict[str, Any] | None, right: dict[str, Any] | None) -> int:
    for rec in (left, right):
        if rec is not None and isinstance(rec.get("rank"), int):
            return rec["rank"]
    return 0


def compare_runs(
    left_data: dict[str, Any],
    right_data: dict[str, Any],
    *,
    left_label: str = "minimal",
    right_label: str = "loaded",
) -> tuple[str, bool]:
    left_map = index_by_name(left_data)
    right_map = index_by_name(right_data)

    all_names = sorted(
        set(left_map) | set(right_map),
        key=lambda n: (rank_of(left_map.get(n), right_map.get(n)), n),
    )

    only_left = [n for n in all_names if n not in right_map]
    only_right = [n for n in all_names if n not in left_map]
    common_names = [n for n in all_names if n in left_map and n in right_map]

    platform_names = platform_libraries(left_data, right_data)
    outcome_diffs: list[tuple[int, str, dict[str, Any], dict[str, Any]]] = []
    sys_path_diffs: list[tuple[int, str, list[str], list[str], bool]] = []
    shared_lib_diffs: list[tuple[int, str, list[str], list[str], bool]] = []
    foreign_libs: list[tuple[int, str, str, list[str]]] = []

    def diff(left: set[str], right: set[str]) -> tuple[list[str], list[str], bool]:
        only_l, only_r = sorted(left - right), sorted(right - left)
        expected = all(expected_difference(p, platform_names) for p in only_l + only_r)
        return only_l, only_r, expected

    for name in common_names:
        left_rec = left_map[name]
        right_rec = right_map[name]
        rank = rank_of(left_rec, right_rec)

        if record_works(left_rec) != record_works(right_rec):
            outcome_diffs.append((rank, name, left_rec, right_rec))

        left_sp = extract_system_paths(left_rec)
        right_sp = extract_system_paths(right_rec)
        if left_sp != right_sp:
            sys_path_diffs.append((rank, name, *diff(left_sp, right_sp)))

        left_sh = extract_shared_libs(left_rec)
        right_sh = extract_shared_libs(right_rec)
        if left_sh != right_sh:
            shared_lib_diffs.append((rank, name, *diff(left_sh, right_sh)))

        for label, rec in ((left_label, left_rec), (right_label, right_rec)):
            foreign = sorted(extract_non_platform_libs(rec))
            if foreign:
                foreign_libs.append((rank, name, label, foreign))

    unexpected = bool(
        only_left
        or only_right
        or outcome_diffs
        or foreign_libs
        or any(not d[4] for d in sys_path_diffs)
        or any(not d[4] for d in shared_lib_diffs)
    )
    has_diff = unexpected

    left_worked = sum(1 for r in left_map.values() if record_works(r))
    right_worked = sum(1 for r in right_map.values() if record_works(r))

    lines: list[str] = [
        f"## Corpus comparison: {left_label} vs {right_label}",
        "",
        f"- **{left_label}**: {left_worked} of {len(left_map)} work"
        + (f" (mode: `{left_data['mode']}`)" if "mode" in left_data else ""),
        f"- **{right_label}**: {right_worked} of {len(right_map)} work"
        + (f" (mode: `{right_data['mode']}`)" if "mode" in right_data else ""),
    ]

    expected_count = sum(1 for d in sys_path_diffs + shared_lib_diffs if d[4])
    if not unexpected:
        lines.append(
            "- **Result**: No unexpected differences"
            + (f" ({expected_count} expected, all platform packages)." if expected_count else ".")
        )
    else:
        parts = [
            f"{len(outcome_diffs)} outcome",
            f"{sum(1 for d in sys_path_diffs if not d[4])} `system_paths`",
            f"{sum(1 for d in shared_lib_diffs if not d[4])} linked shared library",
            f"{len(foreign_libs)} non-platform linked library",
        ]
        if only_left or only_right:
            parts.append(f"{len(only_left) + len(only_right)} unmatched library")
        lines.append(f"- **Unexpected differences**: {', '.join(parts)}.")

    if only_left or only_right:
        lines.extend(["", "### Unmatched libraries", ""])
        if only_left:
            lines.append(f"- Only in **{left_label}**: {format_code_list(only_left)}")
        if only_right:
            lines.append(f"- Only in **{right_label}**: {format_code_list(only_right)}")

    lines.extend(["", "### Worked in one and not the other", ""])
    if outcome_diffs:
        lines.append(
            f"| Rank | Library | {escape_cell(left_label, 40)} | {escape_cell(right_label, 40)} | Error |"
        )
        lines.append("|---:|---|---|---|---|")
        for rank, name, left_rec, right_rec in outcome_diffs:
            err_parts: list[str] = []
            if not record_works(left_rec) and left_rec.get("error_line"):
                err_parts.append(f"{left_label}: {left_rec['error_line']}")
            if not record_works(right_rec) and right_rec.get("error_line"):
                err_parts.append(f"{right_label}: {right_rec['error_line']}")
            err_text = escape_cell(" ; ".join(err_parts)) if err_parts else "-"
            lines.append(
                f"| {rank} | `{escape_cell(name, 40)}` | {escape_cell(format_outcome(left_rec), 40)} "
                f"| {escape_cell(format_outcome(right_rec), 40)} | {err_text} |"
            )
    else:
        lines.append("None.")

    lines.extend(["", "### Linked libraries that are not the platform's", ""])
    if foreign_libs:
        lines.append("| Rank | Library | Machine | Libraries |")
        lines.append("|---:|---|---|---|")
        for rank, name, label, libs in foreign_libs:
            lines.append(
                f"| {rank} | `{escape_cell(name, 40)}` | {escape_cell(label, 40)} "
                f"| {format_code_list(libs)} |"
            )
    else:
        lines.append("None.")

    for title, diffs in (
        ("`system_paths` differences", sys_path_diffs),
        ("Linked shared library differences", shared_lib_diffs),
    ):
        lines.extend(["", f"### {title}", ""])
        if diffs:
            lines.append(
                f"| Rank | Library | Only in {escape_cell(left_label, 40)} "
                f"| Only in {escape_cell(right_label, 40)} | Expected |"
            )
            lines.append("|---:|---|---|---|---|")
            for rank, name, left_only, right_only, expected in diffs:
                lines.append(
                    f"| {rank} | `{escape_cell(name, 40)}` "
                    f"| {format_code_list(left_only)} | {format_code_list(right_only)} "
                    f"| {'yes (platform package)' if expected else '**no**'} |"
                )
        else:
            lines.append("None.")

    return ("\n".join(lines) + "\n", has_diff)


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Compare two corpus results.json files and emit a Markdown report."
    )
    parser.add_argument(
        "left",
        type=Path,
        help="First results.json file or directory of shard results (e.g. minimal).",
    )
    parser.add_argument(
        "right",
        type=Path,
        help="Second results.json file or directory of shard results (e.g. loaded).",
    )
    parser.add_argument(
        "--left-label",
        default="minimal",
        help="Display label for the first results file (default: minimal).",
    )
    parser.add_argument(
        "--right-label",
        default="loaded",
        help="Display label for the second results file (default: loaded).",
    )
    parser.add_argument(
        "--fail-on-diff",
        action="store_true",
        help="Exit with status 1 if any unexpected difference is found: differences in "
        "outcome, in recorded system paths or linked libraries other than libraries of "
        "allowlisted platform packages, or a linked library that is not the platform's.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        left_data = load_results(args.left)
        right_data = load_results(args.right)
    except CompareError as exc:
        sys.stderr.write(f"error: {exc}\n")
        return 1

    report, has_diff = compare_runs(
        left_data,
        right_data,
        left_label=args.left_label,
        right_label=args.right_label,
    )
    sys.stdout.write(report)
    if args.fail_on_diff and has_diff:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
